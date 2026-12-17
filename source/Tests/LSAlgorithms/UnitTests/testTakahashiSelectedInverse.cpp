// SPDX-FileCopyrightText: CERN
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cmath>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <Eigen/Dense>
#include <Eigen/SparseCholesky>

#include <tut/tut.hpp>

#include <TSparseMatrix.h>

namespace tut
{
struct test_TakahashiSelectedInverse
{
};
typedef test_group<test_TakahashiSelectedInverse> factory;
typedef factory::object object;
} // namespace tut

namespace
{
tut::factory tf("Test Takahashi selected inverse");

using Triplets = std::vector<Eigen::Triplet<double>>;

TSparseMatrix fromTriplets(int rows, int cols, const Triplets &t)
{
	TSparseMatrix m(rows, cols);
	m.setFromTriplets(t.begin(), t.end());
	m.makeCompressed();
	return m;
}

/// Random sparse matrix with nnzPerRow entries per row, columns picked in [0, cols)
TSparseMatrix randomSparse(int rows, int cols, int nnzPerRow, std::mt19937 &gen)
{
	std::uniform_int_distribution<int> colDist(0, cols - 1);
	std::uniform_real_distribution<double> valDist(-1.0, 1.0);
	Triplets t;
	for (int i = 0; i < rows; ++i)
	{
		std::set<int> used;
		while (static_cast<int>(used.size()) < nnzPerRow)
			used.insert(colDist(gen));
		for (int c : used)
			t.emplace_back(i, c, valDist(gen) + (valDist(gen) > 0 ? 0.5 : -0.5));
	}
	return fromTriplets(rows, cols, t);
}

/// Selected inverse of N as LGC computes it: LDLT of the symmetrically scaled N, then Takahashi
TSparseMatrix selectedInverse(const TSparseMatrix &N, const TSparseMatrix *augmentedPattern)
{
	TVector scaling;
	TSparseMatrix Nscaled = TSparseUtils::createSymmetricScaling(N, scaling);
	Eigen::SimplicialLDLT<TSparseMatrix> ldlt;
	ldlt.compute(Nscaled);
	tut::ensure("LDLT succeeded", ldlt.info() == Eigen::Success);
	return TSparseUtils::takahashiSelectedInverse(ldlt, scaling, augmentedPattern);
}

/// Largest error of the stored entries of Q against the dense inverse, relative to max|Qdense|
double maxRelErrorOnStoredEntries(const TSparseMatrix &Q, const Eigen::MatrixXd &Qdense)
{
	const double scale = Qdense.cwiseAbs().maxCoeff();
	double err = 0.0;
	for (int c = 0; c < Q.outerSize(); ++c)
		for (TSparseMatrix::InnerIterator it(Q, c); it; ++it)
			err = std::max(err, std::abs(it.value() - Qdense(it.row(), it.col())) / scale);
	return err;
}

/// Largest relative error of diagMQMt(M, Q) against diag(M * Qdense * M^T)
double maxRelErrorDiagMQMt(const TSparseMatrix &M, const TSparseMatrix &Q, const Eigen::MatrixXd &Qdense)
{
	const Eigen::MatrixXd Md(M);
	const TVector expected = (Md * Qdense * Md.transpose()).diagonal();
	const TVector actual = TSparseUtils::diagMQMt(M, Q);
	return (actual - expected).cwiseAbs().maxCoeff() / expected.cwiseAbs().maxCoeff();
}

/// Number of entries of pattern P (lower triangle) that Q does not store
int missingEntries(const TSparseMatrix &P, const TSparseMatrix &Q)
{
	int missing = 0;
	for (int c = 0; c < P.outerSize(); ++c)
		for (TSparseMatrix::InnerIterator it(P, c); it; ++it)
		{
			bool found = false;
			for (TSparseMatrix::InnerIterator q(Q, it.col()); q; ++q)
				if (q.row() == it.row())
				{
					found = true;
					break;
				}
			if (!found)
				++missing;
		}
	return missing;
}

std::string str(double v)
{
	return std::to_string(v);
}
} // namespace

namespace tut
{
template<>
template<>
void object::test<1>()
{
	set_test_name("Takahashi without augmented pattern matches the dense inverse on its pattern");

	std::mt19937 gen(42);
	const int nUnk = 60;
	TSparseMatrix A = randomSparse(150, nUnk, 3, gen);
	TSparseMatrix N = A.transpose() * A;
	for (int i = 0; i < nUnk; ++i)
		N.coeffRef(i, i) += 1e-3;
	N.makeCompressed();

	const Eigen::MatrixXd Qdense = Eigen::MatrixXd(N).inverse();
	const TSparseMatrix Q = selectedInverse(N, nullptr);
	const double err = maxRelErrorOnStoredEntries(Q, Qdense);
	ensure("selected entries equal dense inverse (rel err " + str(err) + ")", err < 1e-9);
	// the pattern of N must be contained in the selected entries
	ensure_equals("pattern of N included", missingEntries(N, Q), 0);
}

template<>
template<>
void object::test<2>()
{
	set_test_name("Takahashi with an augmented pattern outside the Cholesky fill");

	// Tridiagonal N: L has no fill outside the band, so M^T*M (random columns) reaches far outside of it
	std::mt19937 gen(7);
	const int n = 40;
	Triplets t;
	for (int i = 0; i < n; ++i)
	{
		t.emplace_back(i, i, 4.0);
		if (i + 1 < n)
		{
			t.emplace_back(i, i + 1, -1.0);
			t.emplace_back(i + 1, i, -1.0);
		}
	}
	const TSparseMatrix N = fromTriplets(n, n, t);
	const TSparseMatrix M = randomSparse(30, n, 3, gen);
	const TSparseMatrix pattern = TSparseUtils::symbolicMtM(M);

	const Eigen::MatrixXd Qdense = Eigen::MatrixXd(N).inverse();
	const TSparseMatrix Q = selectedInverse(N, &pattern);
	const double errEntries = maxRelErrorOnStoredEntries(Q, Qdense);
	const double errDiag = maxRelErrorDiagMQMt(M, Q, Qdense);
	ensure("augmented entries equal dense inverse (rel err " + str(errEntries) + ")", errEntries < 1e-9);
	ensure("diag(M Q M^T) equals dense (rel err " + str(errDiag) + ")", errDiag < 1e-9);
}

template<>
template<>
void object::test<3>()
{
	set_test_name("diag(Qvv) as in TLSUniversalMtdComputer: parametric case, B = -I, Pv diagonal");

	// N = A^T Pv A and M = S*A = A: the pattern of M^T*M is the pattern of N
	std::mt19937 gen(3);
	const int nObs = 200, nUnk = 80;
	const TSparseMatrix A = randomSparse(nObs, nUnk, 4, gen);
	std::uniform_real_distribution<double> wDist(0.5, 5.0);
	Triplets tp;
	for (int i = 0; i < nObs; ++i)
		tp.emplace_back(i, i, wDist(gen));
	const TSparseMatrix Pv = fromTriplets(nObs, nObs, tp);
	TSparseMatrix N = A.transpose() * Pv * A;
	N.makeCompressed();
	const TSparseMatrix M = A;
	const TSparseMatrix pattern = TSparseUtils::symbolicMtM(M);

	const Eigen::MatrixXd Qdense = Eigen::MatrixXd(N).inverse();
	const TSparseMatrix Q = selectedInverse(N, &pattern);
	ensure_equals("M^T*M pattern included in N's selected entries", missingEntries(pattern, selectedInverse(N, nullptr)), 0);
	const double errDiag = maxRelErrorDiagMQMt(M, Q, Qdense);
	ensure("diag(M Q M^T) equals dense (rel err " + str(errDiag) + ")", errDiag < 1e-9);
	const double errDiagFactor = maxRelErrorDiagMQMt(M, selectedInverse(N, nullptr), Qdense);
	ensure("diag(M Q M^T) from the factor's pattern equals dense (rel err " + str(errDiagFactor) + ")", errDiagFactor < 1e-9);
}

template<>
template<>
void object::test<4>()
{
	set_test_name("diag(Qvv) as in TLSUniversalMtdComputer: B block-diagonal and constraints (N + A2^T A2)");

	// B made of 2x2 blocks: S = -inv(B), invN1 = inv(B)^T Pv inv(B), N2 = A^T invN1 A + A2^T A2, M = S*A
	std::mt19937 gen(11);
	const int nObs = 160, nUnk = 70, nCnstr = 3;
	const TSparseMatrix A = randomSparse(nObs, nUnk, 3, gen);
	std::uniform_real_distribution<double> dist(0.2, 1.0);
	Triplets tb, tp;
	for (int i = 0; i < nObs; i += 2)
	{
		tb.emplace_back(i, i, -1.0 - dist(gen));
		tb.emplace_back(i + 1, i + 1, -1.0 - dist(gen));
		tb.emplace_back(i, i + 1, 0.3 * dist(gen));
		tp.emplace_back(i, i, 1.0 + dist(gen));
		tp.emplace_back(i + 1, i + 1, 1.0 + dist(gen));
	}
	const TSparseMatrix B = fromTriplets(nObs, nObs, tb);
	const TSparseMatrix Pv = fromTriplets(nObs, nObs, tp);
	const TSparseMatrix invB = TSparseMatrix(Eigen::MatrixXd(B).inverse().sparseView());
	const TSparseMatrix invN1 = invB.transpose() * Pv * invB;
	const TSparseMatrix A2 = randomSparse(nCnstr, nUnk, 5, gen);
	TSparseMatrix N2 = A.transpose() * invN1 * A;
	N2 += A2.transpose() * A2;
	N2.makeCompressed();
	const TSparseMatrix M = -invB * A;
	const TSparseMatrix pattern = TSparseUtils::symbolicMtM(M);

	const Eigen::MatrixXd Qdense = Eigen::MatrixXd(N2).inverse();
	const TSparseMatrix Q = selectedInverse(N2, &pattern);
	ensure_equals("M^T*M pattern included in N2's selected entries", missingEntries(pattern, selectedInverse(N2, nullptr)), 0);
	const double errDiag = maxRelErrorDiagMQMt(M, Q, Qdense);
	ensure("diag(M Q M^T) equals dense (rel err " + str(errDiag) + ")", errDiag < 1e-9);
	const double errDiagFactor = maxRelErrorDiagMQMt(M, selectedInverse(N2, nullptr), Qdense);
	ensure("diag(M Q M^T) from the factor's pattern equals dense (rel err " + str(errDiagFactor) + ")", errDiagFactor < 1e-9);
}

template<>
template<>
void object::test<5>()
{
	set_test_name("The factor's pattern alone and an empty added pattern give the same matrix");

	std::mt19937 gen(5);
	const int nUnk = 400;
	TSparseMatrix A = randomSparse(1200, nUnk, 4, gen);
	TSparseMatrix N = A.transpose() * A;
	for (int i = 0; i < nUnk; ++i)
		N.coeffRef(i, i) += 1e-3;
	N.makeCompressed();

	const TSparseMatrix noEntries(nUnk, nUnk);
	const TSparseMatrix Q = selectedInverse(N, nullptr);
	const TSparseMatrix Qref = selectedInverse(N, &noEntries);
	ensure("compressed", Q.isCompressed());
	ensure_equals("number of entries", Q.nonZeros(), Qref.nonZeros());
	ensure("more entries than N", Q.nonZeros() > N.nonZeros());

	const double tol = 1e-12 * Eigen::Map<const TVector>(Qref.valuePtr(), Qref.nonZeros()).cwiseAbs().maxCoeff();
	bool sameRows = true;
	double maxDiff = 0.0;
	for (int c = 0; c < nUnk; ++c)
	{
		TSparseMatrix::InnerIterator it(Q, c), ref(Qref, c);
		for (; it && ref; ++it, ++ref)
		{
			sameRows = sameRows && it.row() == ref.row();
			maxDiff = std::max(maxDiff, std::abs(it.value() - ref.value()));
		}
		sameRows = sameRows && !it && !ref;
	}
	ensure("same rows in every column, ascending", sameRows);
	ensure("same values (max diff " + str(maxDiff) + ")", maxDiff <= tol);
}
} // namespace tut
