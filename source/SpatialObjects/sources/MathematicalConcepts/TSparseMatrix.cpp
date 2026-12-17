// SPDX-FileCopyrightText: CERN
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "TSparseMatrix.h"

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <set>
#include <sstream>
#include <utility>
#include <vector>

#include <Eigen/Dense>

#include <Logger.hpp>

namespace TSparseUtils
{
// for a given square matrix, apply a simple, symmetry preserving diagonal scaling, return the scaled matrix and also the diagonal scaling vector
TSparseMatrix createSymmetricScaling(const TSparseMatrix &inputMat, TVector &scalingVector)
{
	if (inputMat.rows() != inputMat.cols())
	{
		throw std::runtime_error("Symmetric Scaling: Matrix must be square");
	}
	// symmetry preserving diagonal matrix scaling (suitable for cholesky)
	scalingVector = inputMat.diagonal().cwiseAbs().cwiseMax(1e-12).cwiseSqrt().cwiseInverse();
	const Eigen::DiagonalMatrix<double, Eigen::Dynamic> D(scalingVector);
	return D * inputMat * D;
}

// preparing the decomposition (and the scaling is desired)
template<class Decomposition>
bool scaleAndDecompose(const TSparseMatrix &A, bool useScaling, TSparseMatrix &AScaled, TVector &scalingVector, Decomposition &solver)
{
	if (A.rows() == 0)
	{
		return true;
	}
	if (useScaling)
	{
		AScaled = createSymmetricScaling(A, scalingVector); // computes scalingVector and AScaled = D*A*D
		solver.compute(AScaled);
	}
	else
	{
		scalingVector = TVector::Ones(A.rows());
		solver.compute(A);
	}
	return solver.info() == Eigen::Success;
}

// utility template to solve with a given decomposition. Only used in TSparseMatrix.cpp
template<typename Decomposition>
bool solveUniqueWithDecomposition(const TSparseMatrix &A, const TVector &b, TVector &sol, bool useScaling = true)
{
	const int nRows = A.rows();
	if (nRows == 0)
	{
		sol.resize(0);
		return true;
	}

	TSparseMatrix AScaled;
	TVector d;
	Decomposition solver;

	if (!scaleAndDecompose(A, useScaling, AScaled, d, solver))
	{
		return false;
	}
	const TVector bScaled = useScaling ? d.asDiagonal() * b : b;
	const TVector y = solver.solve(bScaled);
	sol = useScaling ? d.asDiagonal() * y : y; // scaling case: A' y = b' => A (D y) = b, i.e. D y is the solution of the original system

	const double bNorm = b.norm();
	if (bNorm > 0.0)
	{
		logDebug() << "solve operation relative accuracy |A*x-b|/|b|= " << (A * sol - b).norm() / bNorm;
	}

	return solver.info() == Eigen::Success;
}

// utility template to invert with a given decomposition. Only used in TSparseMatrix.cpp
template<typename Decomposition>
bool invertWithDecomposition(const TSparseMatrix &A, TSparseMatrix &invMat, bool useScaling = true)
{
	const int nRows = A.rows();
	if (nRows == 0)
	{
		invMat.resize(0, 0);
		return true;
	}

	TSparseMatrix AScaled;
	TVector d;
	Decomposition solver;

	if (!scaleAndDecompose(A, useScaling, AScaled, d, solver))
	{
		return false;
	}

	const Eigen::DiagonalMatrix<double, Eigen::Dynamic> D(d);
	Eigen::MatrixXd inverse = Eigen::MatrixXd::Zero(nRows, nRows);
	// variable to estimate the condition number
	double maxRatio = 0;
#pragma omp parallel for
	for (int i = 0; i < nRows; ++i)
	{
		TVector bScaled = TVector::Unit(nRows, i);
		if (useScaling)
			bScaled = D * bScaled;

		TVector y = solver.solve(bScaled);
		maxRatio = std::max(maxRatio, y.norm());
		TVector sol = useScaling ? D * y : y; // scaling case: A' y = b' => A (D y) = b, i.e. D y is the solution of the original system
		inverse.col(i) = sol;
	}
	if (maxRatio > 1e+12)
	{
		std::stringstream msg;
		msg << std::scientific << std::setprecision(3) << "Condition number estimate = " << maxRatio << " indicating ill-conditioned matrix, possibly singular.";
		logWarning() << msg.str();
	}

	invMat = inverse.sparseView();
	return true;
}

/*!
		\brief Main method for inverting sparse matrices
		\param[in]  sparseMat The sparse matrix to be inverted
		\param[out] invMat    The resulting inverted matrix.
*/
bool inverse(const TSparseMatrix &sparseMat, TSparseMatrix &invMat, bool isSPD)
{
	auto nRows = sparseMat.rows();
	auto nCols = sparseMat.cols();

	if (!sparseMat.isCompressed())
		throw std::runtime_error("inverse() method requires a sparse matrix in compressed mode. Call .makeCompressed() before passing.");
	if (nRows != nCols)
	{
		logDebug() << "The given matrix A is not a square matrix to inverse!";
		return false;
	}
	bool invertSuccess;
	if (isSPD)
	{
		invertSuccess = invertWithDecomposition<Eigen::SimplicialLDLT<TSparseMatrix>>(sparseMat, invMat);
	}
	else
	{
		invertSuccess = invertWithDecomposition<Eigen::SparseLU<TSparseMatrix>>(sparseMat, invMat);
	}

	return invertSuccess;
}

/*!
		\brief Solves the matricial equation A * X = B, where A is a squared sparse matrix, X and B are vectors
		\param[in]  matA is a square matrix
		\param[in]  vectB is a vector having the same dimension as the square matrix
		\param[out] vectX The resulting solution vector.
*/

bool solveUnique(const TSparseMatrix &matA, const TVector &vectB, TVector &vectX, bool isSPD)
{
	vectX.setZero();

	if (!matA.isCompressed())
		throw std::runtime_error("solveUnique() method requires a sparse matrix in compressed mode. Call .makeCompressed() before passing.");
	// A must be a square matrix in our case, and the number of B vector elements must be the same!
	if (matA.rows() != matA.cols() || vectB.rows() != matA.rows())
	{
		logDebug() << "The given matrix A is not a square matrix, or the number of vector B elements does not correspond to A dimensions!";
		return false;
	}
	bool solveSuccess = false;
	if (isSPD)
	{
		solveSuccess = solveUniqueWithDecomposition<Eigen::SimplicialLDLT<TSparseMatrix>>(matA, vectB, vectX);
		if (solveSuccess)
		{
			logDebug() << "Cholesky method is used for solving the equations system!";
		}
		else
		{
			logDebug() << "Cholesky method failed for solving the equations system! Check if matrix is symmetric and positive definite. ";
		}
	}
	else
	{
		solveSuccess = solveUniqueWithDecomposition<Eigen::SparseLU<TSparseMatrix>>(matA, vectB, vectX);
		if (solveSuccess)
		{
			logDebug() << "SparseLU method is used for solving the equations system!";
		}
		else
		{
			logDebug() << "SparseLU method failed for solving the equations system!";
		}
	}
	return solveSuccess;
}

inline double ABij(const TSparseMatrix &A, const TSparseMatrix &B, int i, int j)
{
	const Eigen::Index u(A.cols());
	double sum(0.0);

#pragma omp parallel for reduction(+ : sum)
	for (Eigen::Index r = 0; r < u; r++)
	{
		sum += A.coeff(i, r) * B.coeff(r, j);
	}

	return sum;
}

/*!
		\brief Optimized multiplication routine that returns the main diagonal of A*B*A'
		\param[in]  A sparse matrix
		\param[in]  B sparse matrix
		\param[out] res The resulting diagonal vector.
*/

TVector &multABATasDiag(TVector &res, const TSparseMatrix &A, const TSparseMatrix &B)
{
	const auto obs(A.rows());
	const auto ukn(A.cols());

	res.resize(obs);
	res.setZero();

	// TSparseMatrix AB(A*B);
#pragma omp parallel for
	for (Eigen::Index n = 0; n < obs; n++)
	{
		for (Eigen::Index u = 0; u < ukn; u++)
		{
			// for unknowns (u= num unknowns)
			// double abij = AB.coeff(n,u) ;
			double abij = ABij(A, B, (int)n, (int)u);
			res(n) += abij * A.coeff(n, u);
		}
	}
	return res;
}

double &checkedCoeffRef(TSparseMatrix &mat, int row, int col)
{
	bool isOutOfBound = !(row >= 0 && row < mat.rows() && col >= 0 && col < mat.cols());
	if (isOutOfBound)
	{
		throw std::runtime_error("Attempting to get reference of matrix entry at index (" + std::to_string(row) + " , " + std::to_string(col) + ") of ("
			+ std::to_string(mat.rows()) + " , " + std::to_string(mat.cols()) + ") dimensional matrix.");
	}
	return mat.coeffRef(row, col);
}

double &checkedCoeffRef(TVector &vec, int row)
{
	bool isOutOfBound = !(row >= 0 && row < vec.rows());
	if (isOutOfBound)
	{
		throw std::runtime_error("Attempting to get reference of vector entry at index " + std::to_string(row) + " of " + std::to_string(vec.rows()) + " dimensional vector.");
	}
	return vec.coeffRef(row);
}

bool isPositiveDefinite(const Eigen::MatrixXd &mat)
{
	if (mat.cols() != mat.rows())
	{
		throw std::runtime_error("test for positive definiteness only possible for square matrices");
	}
	// Compute the eigenvalues of the matrix
	Eigen::SelfAdjointEigenSolver<Eigen::MatrixXd> solver(mat);
	if (solver.info() != Eigen::Success)
	{
		throw std::runtime_error("Eigenvalue computation failed!");
	}
	// test pos definiteness
	Eigen::Vector3d eigenvalues = solver.eigenvalues();
	bool isPositiveDefinite = (eigenvalues.array() > 0).all();
	return isPositiveDefinite;
}

void saveToMatrixMarket(const std::string &filename, const Eigen::SparseMatrix<double> &matrix)
{
	std::ofstream out(filename);
	if (!out.is_open())
	{
		throw std::runtime_error("Cannot open file: " + filename);
	}
	out << std::setprecision(17);
	// Header
	out << "%%MatrixMarket matrix format: row, column, value, indices 1-based \n";
	out << matrix.rows() << " " << matrix.cols() << " " << matrix.nonZeros() << "\n";

	// Write non-zeros (1-based indices; loop handles ColMajor/RowMajor via InnerIterator)
	for (int k = 0; k < matrix.outerSize(); ++k)
	{
		for (Eigen::SparseMatrix<double>::InnerIterator it(matrix, k); it; ++it)
		{
			out << (it.row() + 1) << " " << (it.col() + 1) << " " << it.value() << "\n";
		}
	}

	out.close();
}

TSparseMatrix symbolicMtM(const TSparseMatrix &M)
{
	// Compute the sparsity pattern of M^T * M without numeric values.
	// For each column j of M^T (= row j of M), find all nonzero column indices.
	// The pattern of M^T * M has entry (j,k) if columns j and k of M^T share a nonzero row,
	// i.e., if there exists some row i where both M(i,j) != 0 and M(i,k) != 0.
	const int n = static_cast<int>(M.cols());
	std::vector<TTriplet> triplets;

	// M is column-major. Build a row-to-columns map.
	std::vector<std::vector<int>> rowCols(M.rows());
	for (int col = 0; col < M.outerSize(); ++col)
	{
		for (TSparseMatrix::InnerIterator it(M, col); it; ++it)
		{
			rowCols[it.row()].push_back(col);
		}
	}

	// For each row, all pairs of column indices contribute to the pattern
	std::vector<std::set<int>> colSets(n);
	for (int i = 0; i < static_cast<int>(rowCols.size()); ++i)
	{
		const auto &cols = rowCols[i];
		for (size_t a = 0; a < cols.size(); ++a)
		{
			for (size_t b = a; b < cols.size(); ++b)
			{
				colSets[cols[a]].insert(cols[b]);
				colSets[cols[b]].insert(cols[a]);
			}
		}
	}

	for (int j = 0; j < n; ++j)
	{
		for (int k : colSets[j])
		{
			triplets.emplace_back(j, k, 1.0); // value doesn't matter, just structure
		}
	}

	TSparseMatrix result(n, n);
	result.setFromTriplets(triplets.begin(), triplets.end());
	result.makeCompressed();
	return result;
}

TVector diagMQMt(const TSparseMatrix &M, const TSparseMatrix &Q)
{
	// Compute diag(M * Q * M^T) using sparse Q.
	// Element i = sum_{j,k} M_{ij} * Q_{jk} * M_{ik}
	// We iterate over nonzero pairs (i,j) in M, and for each such j,
	// iterate over nonzero entries Q_{j,k}, and accumulate M_{ik} * Q_{jk} * M_{ij}.
	const int nRows = static_cast<int>(M.rows());
	TVector result = TVector::Zero(nRows);

	// Build row-wise access to M (M is column-major)
	// For each row i: list of (col, value) pairs
	std::vector<std::vector<std::pair<int, double>>> Mrows(nRows);
	for (int col = 0; col < M.outerSize(); ++col)
	{
		for (TSparseMatrix::InnerIterator it(M, col); it; ++it)
		{
			Mrows[it.row()].emplace_back(col, it.value());
		}
	}

	// For each row i of M
	for (int i = 0; i < nRows; ++i)
	{
		const auto &row = Mrows[i];
		double sum = 0.0;
		for (size_t a = 0; a < row.size(); ++a)
		{
			int j = row[a].first;
			double Mij = row[a].second;
			for (size_t b = 0; b < row.size(); ++b)
			{
				int k = row[b].first;
				double Mik = row[b].second;
				// Q is symmetric, so Q(j,k) == Q(k,j). Look up whichever is stored.
				double Qjk = Q.coeff(j, k);
				sum += Mij * Qjk * Mik;
			}
		}
		result[i] = sum;
	}
	return result;
}

// Selected inverse on the pattern of the factor itself. Reads L in place and keeps one value per entry of L
// until Q is written in the original ordering.
static TSparseMatrix selectedInverseOnFactorPattern(const Eigen::SimplicialLDLT<TSparseMatrix> &ldlt, const TVector &scalingVector)
{
	using StorageIndex = TSparseMatrix::StorageIndex;
	const TSparseMatrix &L = ldlt.matrixL().nestedExpression(); // strictly lower triangle by columns, rows ascending
	const TVector D = ldlt.vectorD();
	const StorageIndex n = static_cast<StorageIndex>(D.size());
	const StorageIndex *Lp = L.outerIndexPtr();
	const StorageIndex *Li = L.innerIndexPtr();
	const double *Lx = L.valuePtr();

	// Q in the ordering of the factorization: Qlow on the entries of L, Qdiag on the diagonal
	std::vector<double> Qlow(L.nonZeros());
	std::vector<double> Qdiag(n);

	// Takahashi recursion (Erisman-Tinney), columns right to left, with S_j = rows of column j of L:
	// Q(i,j) = -sum_{k in S_j} L(k,j) * Q(i,k) for i in S_j, then Q(j,j) = 1/D(j) - sum_{k in S_j} L(k,j) * Q(k,j).
	// Q(a,b) of two rows a > b of S_j is an entry of column b. It enters Q(a,j) with L(b,j) and Q(b,j) with L(a,j),
	// which adds up the terms of every sum with k ascending.
	std::vector<double> q;
	for (StorageIndex j = n - 1; j >= 0; --j)
	{
		const StorageIndex *Sj = Li + Lp[j];
		const double *Lj = Lx + Lp[j];
		const StorageIndex m = Lp[j + 1] - Lp[j];
		q.assign(m, 0.0);
		for (StorageIndex tb = 0; tb < m; ++tb)
		{
			const StorageIndex b = Sj[tb];
			q[tb] -= Lj[tb] * Qdiag[b];
			const StorageIndex *p = Li + Lp[b];
			const StorageIndex *const pEnd = Li + Lp[b + 1];
			const bool bisect = (pEnd - p) > 8 * (m - tb); // column b is much longer than the rest of S_j
			for (StorageIndex ta = tb + 1; ta < m && p != pEnd; ++ta)
			{
				const StorageIndex a = Sj[ta];
				if (bisect)
					p = std::lower_bound(p, pEnd, a);
				else
					while (p != pEnd && *p < a)
						++p;
				if (p == pEnd || *p != a)
					continue;
				const double Qab = Qlow[p - Li];
				q[ta] -= Lj[tb] * Qab;
				q[tb] -= Lj[ta] * Qab;
			}
		}
		double qjj = 1.0 / D[j];
		for (StorageIndex t = 0; t < m; ++t)
		{
			Qlow[Lp[j] + t] = q[t];
			qjj -= Lj[t] * q[t];
		}
		Qdiag[j] = qjj;
	}

	// Q = D_s * P^T * Q_perm * P * D_s in the original ordering, both triangles
	const auto &Pinv = ldlt.permutationPinv().indices();
	auto unknownAt = [&Pinv](StorageIndex position) { return Pinv.size() > 0 ? Pinv[position] : position; };
	std::vector<StorageIndex> next(n, 1); // entries per column, counting the diagonal
	for (StorageIndex b = 0; b < n; ++b)
	{
		next[unknownAt(b)] += Lp[b + 1] - Lp[b];
		for (StorageIndex p = Lp[b]; p < Lp[b + 1]; ++p)
			++next[unknownAt(Li[p])];
	}
	TSparseMatrix Q(n, n);
	Q.resizeNonZeros(2 * L.nonZeros() + n);
	StorageIndex *Qp = Q.outerIndexPtr();
	StorageIndex *Qi = Q.innerIndexPtr();
	double *Qx = Q.valuePtr();
	for (StorageIndex c = 0; c < n; ++c)
	{
		Qp[c + 1] = Qp[c] + next[c];
		next[c] = Qp[c];
	}
	auto put = [&](StorageIndex row, StorageIndex col, double value) {
		const StorageIndex k = next[col]++;
		Qi[k] = row;
		Qx[k] = (value * scalingVector[row]) * scalingVector[col];
	};
	for (StorageIndex b = 0; b < n; ++b)
	{
		const StorageIndex ub = unknownAt(b);
		put(ub, ub, Qdiag[b]);
		for (StorageIndex p = Lp[b]; p < Lp[b + 1]; ++p)
		{
			const StorageIndex ua = unknownAt(Li[p]);
			put(ua, ub, Qlow[p]);
			put(ub, ua, Qlow[p]);
		}
	}

	// rows of every column in ascending order
	std::vector<std::pair<StorageIndex, double>> column;
	for (StorageIndex c = 0; c < n; ++c)
	{
		column.clear();
		for (StorageIndex k = Qp[c]; k < Qp[c + 1]; ++k)
			column.emplace_back(Qi[k], Qx[k]);
		std::sort(column.begin(), column.end(), [](const auto &lhs, const auto &rhs) { return lhs.first < rhs.first; });
		for (StorageIndex k = Qp[c]; k < Qp[c + 1]; ++k)
		{
			Qi[k] = column[k - Qp[c]].first;
			Qx[k] = column[k - Qp[c]].second;
		}
	}
	return Q;
}

TSparseMatrix takahashiSelectedInverse(const Eigen::SimplicialLDLT<TSparseMatrix> &ldlt, const TVector &scalingVector, const TSparseMatrix *augmentedPattern)
{
	if (augmentedPattern == nullptr)
		return selectedInverseOnFactorPattern(ldlt, scalingVector);

	// LDLT gives P * A_scaled * P^T = L * D * L^T
	// => Q_original = D_s * P^T * (LDL^T)^{-1} * P * D_s
	const TVector D = ldlt.vectorD();
	const auto &Pinv = ldlt.permutationPinv();
	const int n = static_cast<int>(D.size());

	TSparseMatrix Lmat = ldlt.matrixL(); // unit lower triangular in permuted space

	// Build working pattern: L merged with the augmented pattern (permuted into factorization ordering)
	TSparseMatrix Laug;
	{
		TSparseMatrix augPerm;
		augPerm = augmentedPattern->twistedBy(ldlt.permutationP());

		// Lower-triangle rows per column: L's pattern plus the augmented entries
		std::vector<std::set<int>> rowsInCol(n);
		for (int col = 0; col < Lmat.outerSize(); ++col)
			for (TSparseMatrix::InnerIterator it(Lmat, col); it; ++it)
				if (it.row() > col)
					rowsInCol[col].insert(static_cast<int>(it.row()));
		for (int col = 0; col < augPerm.outerSize(); ++col)
			for (TSparseMatrix::InnerIterator it(augPerm, col); it; ++it)
			{
				const int r = static_cast<int>(it.row()), c = static_cast<int>(it.col());
				if (r != c)
					rowsInCol[std::min(r, c)].insert(std::max(r, c));
			}

		// Close the pattern under the recursion below: Q(i,j) needs Q(i,k) for every k in S_j (k > j).
		// Those entries lie in columns > j, so one pass with ascending j adds everything that is needed.
		// L's own pattern is already closed; without this, entries outside it would be read as 0.
		for (int j = 0; j < n; ++j)
		{
			std::vector<int> Sj;
			for (TSparseMatrix::InnerIterator it(Lmat, j); it; ++it)
				if (it.row() > j)
					Sj.push_back(static_cast<int>(it.row()));
			for (int i : rowsInCol[j])
				for (int k : Sj)
					if (i != k)
						rowsInCol[std::min(i, k)].insert(std::max(i, k));
		}

		std::vector<TTriplet> triplets;
		triplets.reserve(Lmat.nonZeros() + augPerm.nonZeros());
		for (int col = 0; col < Lmat.outerSize(); ++col)
			for (TSparseMatrix::InnerIterator it(Lmat, col); it; ++it)
				triplets.emplace_back(it.row(), it.col(), it.value());
		for (int col = 0; col < n; ++col)
			for (int r : rowsInCol[col])
				triplets.emplace_back(r, col, 0.0);
		Laug.resize(n, n);
		Laug.setFromTriplets(triplets.begin(), triplets.end());
		Laug.makeCompressed();
	}

	// Allocate Q with same structure as Laug (lower triangle), values zeroed.
	// Must NOT use Eigen's setZero() which destroys the structural pattern.
	TSparseMatrix Qperm = Laug;
	for (int col = 0; col < Qperm.outerSize(); ++col)
		for (TSparseMatrix::InnerIterator it(Qperm, col); it; ++it)
			it.valueRef() = 0.0;

	// Symmetric access helpers (we store lower triangle only)
	auto getQ = [&](int i, int j) -> double { return (i >= j) ? Qperm.coeff(i, j) : Qperm.coeff(j, i); };
	auto setQ = [&](int i, int j, double val) {
		if (i >= j)
			Qperm.coeffRef(i, j) = val;
		else
			Qperm.coeffRef(j, i) = val;
	};

	// Takahashi recursion (Erisman-Tinney), columns right to left.
	// S_j = {k > j : L_{kj} != 0}
	// Off-diagonal (i > j): Q_{ij} = -sum_{k in S_j} L_{kj} * Q_{ik}
	// Diagonal:              Q_{jj} = 1/D_j - sum_{k in S_j} L_{kj} * Q_{kj}
	// Off-diagonals must be computed before diagonal (diagonal uses Q_{kj} from same column).
	for (int j = n - 1; j >= 0; --j)
	{
		// Collect S_j from original L (not augmented — augmented entries have L_{kj}=0)
		std::vector<std::pair<int, double>> Sj;
		for (TSparseMatrix::InnerIterator it(Lmat, j); it; ++it)
			if (it.row() > j)
				Sj.emplace_back(it.row(), it.value());

		// Off-diagonal entries first
		for (TSparseMatrix::InnerIterator it(Laug, j); it; ++it)
		{
			int i = static_cast<int>(it.row());
			if (i <= j)
				continue;
			double qij = 0.0;
			for (const auto &[k, Lkj] : Sj)
				qij -= Lkj * getQ(i, k);
			setQ(i, j, qij);
		}

		// Diagonal
		double qjj = 1.0 / D[j];
		for (const auto &[k, Lkj] : Sj)
			qjj -= Lkj * getQ(k, j);
		setQ(j, j, qjj);
	}

	// Symmetrize: Q_full = lower + upper - diagonal
	TSparseMatrix QpermFull = Qperm + TSparseMatrix(Qperm.transpose());
	for (int i = 0; i < n; ++i)
		QpermFull.coeffRef(i, i) = Qperm.coeff(i, i);

	// Un-permute and un-scale: Q = D_s * P^T * Q_perm * P * D_s
	const Eigen::DiagonalMatrix<double, Eigen::Dynamic> Ds(scalingVector);
	TSparseMatrix Qscaled;
	Qscaled = QpermFull.twistedBy(Pinv);
	TSparseMatrix Q = Ds * Qscaled * Ds;
	Q.makeCompressed();
	return Q;
}

} // namespace TSparseUtils
