// SPDX-FileCopyrightText: CERN
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "TCovarianceProvider.h"

#include <algorithm>
#include <numeric>
#include <stdexcept>
#include <string>
#include <utility>

TCovarianceProvider::TCovarianceProvider(std::unique_ptr<Eigen::SimplicialLDLT<TSparseMatrix>> ldlt, TVector scaling, TDenseMatrix X, TDenseMatrix ScInv) :
	fLDLT(std::move(ldlt)), fScaling(std::move(scaling)), fX(std::move(X)), fScInv(std::move(ScInv))
{
	if (!fLDLT)
		throw std::invalid_argument("TCovarianceProvider needs a factorization.");
	if (fLDLT->rows() != fScaling.size())
		throw std::invalid_argument("TCovarianceProvider: factorization and scaling sizes differ.");
	if (fX.size() != 0 && (fX.rows() != fScaling.size() || fScInv.rows() != fX.cols() || fScInv.cols() != fX.cols()))
		throw std::invalid_argument("TCovarianceProvider: constraint data has wrong dimensions.");
	fInvDl = fLDLT->vectorD().cwiseInverse();
}

TDenseMatrix TCovarianceProvider::block(const std::vector<int> &unknowns) const
{
	const int n = size();
	const int k = static_cast<int>(unknowns.size());
	for (int idx : unknowns)
		if (idx < 0 || idx >= n)
			throw std::out_of_range("TCovarianceProvider: unknown index " + std::to_string(idx) + " outside [0, " + std::to_string(n) + ").");

	TDenseMatrix Q(k, k);
	if (k == 0)
		return Q;

	// N2^{-1} = D * Ns^{-1} * D: one column of D per requested unknown
	std::vector<Eigen::Triplet<double>> entries;
	entries.reserve(k);
	for (int c = 0; c < k; ++c)
		entries.emplace_back(unknowns[c], c, fScaling(unknowns[c]));
	Q = scaledNormalInverseForm(entries, k);

	// constraints: Qxx = N2^{-1} - X * Sc^{-1} * X^T
	if (fX.size() != 0)
	{
		TDenseMatrix XJ(k, fX.cols());
		for (int r = 0; r < k; ++r)
			XJ.row(r) = fX.row(unknowns[r]);
		Q -= XJ * fScInv * XJ.transpose();
	}

	// remove the round-off asymmetry of the products
	const TDenseMatrix Qsym = 0.5 * (Q + Q.transpose());
	return fVarianceFactor * Qsym;
}

TDenseMatrix TCovarianceProvider::scaledNormalInverseForm(const std::vector<Eigen::Triplet<double>> &entries, int nbCols) const
{
	// Ns = P^T * L * Dl * L^T * P, so B^T * Ns^{-1} * B = W^T * Dl^{-1} * W with L * W = P * B.
	// W is stored from the first non-zero row of P * B on, the rows before it are zero.
	const int n = size();
	int start = n;
	for (const auto &entry : entries)
		start = std::min(start, position(entry.row()));
	if (start == n)
		return TDenseMatrix::Zero(nbCols, nbCols);

	typedef Eigen::Matrix<double, Eigen::Dynamic, Eigen::Dynamic, Eigen::RowMajor> TRowMajorMatrix;
	TRowMajorMatrix W = TRowMajorMatrix::Zero(n - start, nbCols);
	std::vector<char> reached(n - start, 0);
	for (const auto &entry : entries)
	{
		W(position(entry.row()) - start, entry.col()) = entry.value();
		reached[position(entry.row()) - start] = 1;
	}

	forwardSubstitution(W.data(), reached, start, nbCols);
	return W.transpose() * fInvDl.tail(n - start).asDiagonal() * W;
}

int TCovarianceProvider::position(int unknown) const
{
	const auto &perm = fLDLT->permutationP().indices();
	return perm.size() > 0 ? static_cast<int>(perm(unknown)) : unknown;
}

void TCovarianceProvider::forwardSubstitution(double *W, std::vector<char> &reached, int start, int nbCols) const
{
	// a row is skipped until an entry of P * B or of L has reached it
	const int n = size();
	const auto &L = fLDLT->matrixL().nestedExpression();
	for (int j = start; j < n; ++j)
	{
		if (!reached[j - start])
			continue;
		const double *wj = W + static_cast<Eigen::Index>(j - start) * nbCols;
		for (TSparseMatrix::InnerIterator it(L, j); it; ++it)
		{
			if (it.index() <= j)
				continue;
			double *wi = W + static_cast<Eigen::Index>(it.index() - start) * nbCols;
			const double l = it.value();
			if (nbCols < 8)
				for (int c = 0; c < nbCols; ++c)
					wi[c] -= l * wj[c];
			else
				Eigen::Map<Eigen::RowVectorXd>(wi, nbCols).noalias() -= l * Eigen::Map<const Eigen::RowVectorXd>(wj, nbCols);
			reached[it.index() - start] = 1;
		}
	}
}

std::vector<TDenseMatrix> TCovarianceProvider::propagateBlocks(const TSparseMatrix &J, int blockSize) const
{
	if (J.cols() != size())
		throw std::invalid_argument("TCovarianceProvider: J has " + std::to_string(J.cols()) + " columns, expected " + std::to_string(size()) + ".");
	if (blockSize <= 0 || J.rows() % blockSize != 0)
		throw std::invalid_argument("TCovarianceProvider: the " + std::to_string(J.rows()) + " rows of J are not a multiple of the block size " + std::to_string(blockSize) + ".");

	const int n = size();
	const int nbBlocks = static_cast<int>(J.rows()) / blockSize;
	std::vector<TDenseMatrix> blocks(nbBlocks, TDenseMatrix::Zero(blockSize, blockSize));

	// the blocks sorted by the position of their first non-zero in the elimination order: the blocks of a chunk start close to each other
	typedef Eigen::SparseMatrix<double, Eigen::RowMajor> TRowMajorSparse;
	const TRowMajorSparse Jr = J;
	std::vector<int> first(nbBlocks, n);
	for (int r = 0; r < Jr.rows(); ++r)
		for (TRowMajorSparse::InnerIterator it(Jr, r); it; ++it)
			first[r / blockSize] = std::min(first[r / blockSize], position(static_cast<int>(it.col())));
	std::vector<int> order(nbBlocks);
	std::iota(order.begin(), order.end(), 0);
	std::stable_sort(order.begin(), order.end(), [&first](int a, int b) { return first[a] < first[b]; });

	// about 96 rows of J per pass through L, fewer when W with its up to n rows would exceed 128 MB
	const int chunkColumns = static_cast<int>(std::min<long long>(96, 16000000LL / std::max(n, 1)));
	const int blocksPerChunk = std::max(1, chunkColumns / blockSize);
	std::vector<double> W; // row-major, one row per position from the start of the chunk on, one column per row of J in the chunk
	std::vector<char> reached;
	std::vector<double> sums(static_cast<size_t>(blocksPerChunk) * blockSize * blockSize);
	for (int chunk = 0; chunk < nbBlocks; chunk += blocksPerChunk)
	{
		const int start = first[order[chunk]];
		if (start == n)
			break; // the remaining blocks have empty rows
		const int nbChunkBlocks = std::min(blocksPerChunk, nbBlocks - chunk);
		const int nbCols = nbChunkBlocks * blockSize;
		W.assign(static_cast<size_t>(n - start) * nbCols, 0.0);
		reached.assign(n - start, 0);
		for (int i = 0; i < nbChunkBlocks; ++i)
			for (int k = 0; k < blockSize; ++k)
				for (TRowMajorSparse::InnerIterator it(Jr, order[chunk + i] * blockSize + k); it; ++it)
				{
					const int row = position(static_cast<int>(it.col())) - start;
					W[static_cast<size_t>(row) * nbCols + i * blockSize + k] = fScaling(it.col()) * it.value();
					reached[row] = 1;
				}
		forwardSubstitution(W.data(), reached, start, nbCols);

		// lower triangle of W^T * Dl^{-1} * W for the columns of every block
		std::fill(sums.begin(), sums.end(), 0.0);
		for (int row = 0; row < n - start; ++row)
		{
			if (!reached[row])
				continue;
			const double inv = fInvDl(start + row);
			const double *w = W.data() + static_cast<size_t>(row) * nbCols;
			double *sum = sums.data();
			for (int i = 0; i < nbChunkBlocks; ++i, w += blockSize, sum += blockSize * blockSize)
				for (int a = 0; a < blockSize; ++a)
				{
					const double scaled = inv * w[a];
					for (int b = 0; b <= a; ++b)
						sum[a * blockSize + b] += scaled * w[b];
				}
		}
		for (int i = 0; i < nbChunkBlocks; ++i)
			for (int a = 0; a < blockSize; ++a)
				for (int b = 0; b <= a; ++b)
				{
					const double value = sums[(static_cast<size_t>(i) * blockSize + a) * blockSize + b];
					blocks[order[chunk + i]](a, b) = value;
					blocks[order[chunk + i]](b, a) = value;
				}
	}

	// constraints: Qxx = N2^{-1} - X * Sc^{-1} * X^T
	if (fX.size() != 0)
	{
		const TDenseMatrix JX = J * fX;
		for (int i = 0; i < nbBlocks; ++i)
		{
			const TDenseMatrix JXi = JX.middleRows(i * blockSize, blockSize);
			const TDenseMatrix Q = blocks[i] - JXi * fScInv * JXi.transpose();
			blocks[i] = 0.5 * (Q + Q.transpose());
		}
	}
	for (auto &Q : blocks)
		Q *= fVarianceFactor;
	return blocks;
}

TDenseMatrix TCovarianceProvider::propagate(const TSparseMatrix &J) const
{
	if (J.cols() != size())
		throw std::invalid_argument("TCovarianceProvider: J has " + std::to_string(J.cols()) + " columns, expected " + std::to_string(size()) + ".");

	// unknowns J actually depends on (TSparseMatrix is column major: one outer index per unknown)
	std::vector<int> unknowns;
	for (int col = 0; col < J.outerSize(); ++col)
		for (TSparseMatrix::InnerIterator it(J, col); it; ++it)
			if (it.value() != 0.0)
			{
				unknowns.push_back(col);
				break;
			}

	// fewer rows than unknowns: one forward substitution per row of J instead of one per unknown
	if (J.rows() < static_cast<int>(unknowns.size()))
	{
		std::vector<Eigen::Triplet<double>> entries;
		for (int col : unknowns)
			for (TSparseMatrix::InnerIterator it(J, col); it; ++it)
				entries.emplace_back(col, static_cast<int>(it.row()), fScaling(col) * it.value());
		TDenseMatrix Q = scaledNormalInverseForm(entries, static_cast<int>(J.rows()));
		if (fX.size() != 0)
		{
			const TDenseMatrix JX = J * fX;
			Q -= JX * fScInv * JX.transpose();
		}
		const TDenseMatrix Qsym = 0.5 * (Q + Q.transpose());
		return fVarianceFactor * Qsym;
	}

	TDenseMatrix Jc = TDenseMatrix::Zero(J.rows(), static_cast<int>(unknowns.size()));
	for (int c = 0; c < static_cast<int>(unknowns.size()); ++c)
		Jc.col(c) = TVector(J.col(unknowns[c]));

	return Jc * block(unknowns) * Jc.transpose();
}
