// SPDX-FileCopyrightText: CERN
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "TCovarianceProvider.h"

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

	// N2^{-1} e_j = D * Ns^{-1} * (D e_j): one solve per requested unknown, all at once
	TDenseMatrix E = TDenseMatrix::Zero(n, k);
	for (int c = 0; c < k; ++c)
		E(unknowns[c], c) = fScaling(unknowns[c]);
	const TDenseMatrix Y = fLDLT->solve(E);
	for (int c = 0; c < k; ++c)
		for (int r = 0; r < k; ++r)
			Q(r, c) = fScaling(unknowns[r]) * Y(unknowns[r], c);

	// constraints: Qxx = N2^{-1} - X * Sc^{-1} * X^T
	if (fX.size() != 0)
	{
		TDenseMatrix XJ(k, fX.cols());
		for (int r = 0; r < k; ++r)
			XJ.row(r) = fX.row(unknowns[r]);
		Q -= XJ * fScInv * XJ.transpose();
	}

	// remove the round-off asymmetry of the solves
	const TDenseMatrix Qsym = 0.5 * (Q + Q.transpose());
	return fVarianceFactor * Qsym;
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

	TDenseMatrix Jc = TDenseMatrix::Zero(J.rows(), static_cast<int>(unknowns.size()));
	for (int c = 0; c < static_cast<int>(unknowns.size()); ++c)
		Jc.col(c) = TVector(J.col(unknowns[c]));

	return Jc * block(unknowns) * Jc.transpose();
}
