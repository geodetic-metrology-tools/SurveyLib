// SPDX-FileCopyrightText: CERN
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cmath>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include <Eigen/Dense>

#include <tut/tut.hpp>

#include <TCovarianceProvider.h>
#include <TLSInputMatrices.h>
#include <TLSResultsMatrices.h>
#include <TLSUniversalMtdComputer.h>
#include <UEOIndices.h>

namespace tut
{
struct test_CovarianceProvider
{
};
typedef test_group<test_CovarianceProvider> factory;
typedef factory::object object;
} // namespace tut

namespace
{
tut::factory tf("Test covariance provider");

/*
	Levelling chain of nUnk heights: one difference between each pair of neighbours and one every 5 unknowns, plus (without
	constraints) one absolute height on unknown 0. Parametric (B = -I), random weights. The Cholesky factor of such a chain keeps
	only entries near the diagonal, so Qxx(0, nUnk-1) is not in the stored Qxx but can be asked from the provider.
	With constraints, the absolute height is replaced by nCnstr random linear constraints (datum).
*/
/// 39 neighbour differences + 7 differences every 5 unknowns, + 1 absolute height without constraints
int chainObs(int nbCnstr)
{
	return 46 + (nbCnstr == 0 ? 1 : 0);
}

struct Chain
{
	int nUnk = 40;
	int nCnstr = 0;
	Eigen::MatrixXd A, P, A2;
	TLSInputMatrices im;
	TLSResultsMatrices rm;
	TLSUniversalMtdComputer computer;

	Chain(int nbCnstr, bool keep) : nCnstr(nbCnstr), rm(UEOIndices(40, chainObs(nbCnstr), chainObs(nbCnstr), nbCnstr))
	{
		std::mt19937 gen(5 + nbCnstr);
		std::uniform_real_distribution<double> dist(0.5, 2.0);
		std::vector<std::pair<int, int>> links;
		for (int i = 0; i + 1 < nUnk; ++i)
			links.emplace_back(i, i + 1);
		for (int i = 0; i + 5 < nUnk; i += 5)
			links.emplace_back(i, i + 5);
		const int nObs = static_cast<int>(links.size()) + (nCnstr == 0 ? 1 : 0);
		tut::ensure_equals("number of observations", nObs, chainObs(nCnstr));

		A = Eigen::MatrixXd::Zero(nObs, nUnk);
		P = Eigen::MatrixXd::Zero(nObs, nObs);
		A2 = Eigen::MatrixXd::Zero(nCnstr, nUnk);
		im.initMatrices(UEOIndices(nUnk, nObs, nObs, nCnstr));
		int row = 0;
		for (auto [i, j] : links)
		{
			A(row, i) = -1.0;
			A(row, j) = 1.0;
			++row;
		}
		if (nCnstr == 0)
			A(row++, 0) = 1.0;
		for (int r = 0; r < nObs; ++r)
		{
			P(r, r) = dist(gen);
			im.addWeightMtrxBlock(r, Eigen::MatrixXd::Constant(1, 1, P(r, r)));
			im.setMisclosureVectorElement(r, dist(gen) - 1.0);
			for (int c = 0; c < nUnk; ++c)
				if (A(r, c) != 0.0)
					im.addFirstDgnMtrxElement(r, c, A(r, c));
		}
		im.setSecondDgnMtrxToMinusIdentity();
		for (int r = 0; r < nCnstr; ++r)
		{
			for (int c = r; c < nUnk; c += 7)
			{
				A2(r, c) = dist(gen);
				im.addCnstrFirstDgnMtrxElement(r, c, A2(r, c));
			}
			im.setCnstrMisclosureVectorElement(r, 0.0);
		}
		im.finalizeMatrices();

		computer.setKeepFactorization(keep);
		tut::ensure("computeResults", computer.computeResults(&im, &rm));
		tut::ensure("calcResidusAndVarCovMatrix", computer.calcResidusAndVarCovMatrix(&im, &rm));
	}

	/// Dense reference: Qxx = N^-1, or with constraints Qfree - X Sc^-1 X^T with N = A^T P A + A2^T A2
	Eigen::MatrixXd referenceQxx() const
	{
		Eigen::MatrixXd N = A.transpose() * P * A + A2.transpose() * A2;
		Eigen::MatrixXd Qfree = N.inverse();
		if (nCnstr == 0)
			return Qfree;
		Eigen::MatrixXd X = Qfree * A2.transpose();
		Eigen::MatrixXd Sc = A2 * X;
		return Qfree - X * Sc.inverse() * X.transpose();
	}
};

/*
	Heights h0..h9, observations h0 = 0 and h_i - h_{i-1} = 0, all with weight 1.
	h_i is the sum of the first i+1 observations, so Var(h_i) = i + 1 and Cov(h_i, h_j) = min(i, j) + 1.
	The normal matrix is tridiagonal: the stored Qxx has no entry for (0, 9).
*/
struct UnitChain
{
	const int nUnk = 10;
	TLSInputMatrices im;
	TLSResultsMatrices rm;
	TLSUniversalMtdComputer computer;

	UnitChain() : rm(UEOIndices(10, 10, 10, 0))
	{
		im.initMatrices(UEOIndices(nUnk, nUnk, nUnk, 0));
		for (int r = 0; r < nUnk; ++r)
		{
			im.addWeightMtrxBlock(r, Eigen::MatrixXd::Constant(1, 1, 1.0));
			im.setMisclosureVectorElement(r, 0.0);
			im.addFirstDgnMtrxElement(r, r, 1.0);
			if (r > 0)
				im.addFirstDgnMtrxElement(r, r - 1, -1.0);
		}
		im.setSecondDgnMtrxToMinusIdentity();
		im.finalizeMatrices();

		computer.setKeepFactorization(true);
		tut::ensure("computeResults", computer.computeResults(&im, &rm));
		tut::ensure("calcResidusAndVarCovMatrix", computer.calcResidusAndVarCovMatrix(&im, &rm));
	}
};

double maxAbs(const Eigen::MatrixXd &m)
{
	return m.cwiseAbs().maxCoeff();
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
	set_test_name("No provider unless the factorization is kept");

	ensure_not("default", TLSUniversalMtdComputer().getKeepFactorization());
	Chain chain(0, false);
	ensure("no provider", chain.rm.getCovarianceProvider() == nullptr);
}

template<>
template<>
void object::test<2>()
{
	set_test_name("Block outside the stored Qxx pattern equals the dense inverse");

	Chain chain(0, true);
	const auto &provider = chain.rm.getCovarianceProvider();
	ensure("provider", provider != nullptr);
	ensure_equals("size", provider->size(), chain.nUnk);

	const Eigen::MatrixXd Qref = chain.referenceQxx();
	const int last = chain.nUnk - 1;
	ensure_equals("Qxx(0,last) is not stored", chain.rm.getUnkCovarMtrxElmt(0, last), 0.0);
	ensure("and it is not zero", std::abs(Qref(0, last)) > 1e-3);

	const std::vector<int> idx{0, 17, last, 3};
	const Eigen::MatrixXd Q = provider->block(idx);
	double err = 0.0;
	for (int r = 0; r < 4; ++r)
		for (int c = 0; c < 4; ++c)
			err = std::max(err, std::abs(Q(r, c) - Qref(idx[r], idx[c])));
	ensure("block equals dense (err " + str(err) + ")", err < 1e-10 * maxAbs(Qref));

	// the stored entries agree with the provider
	ensure_equals("diagonal as stored", Q(1, 1), chain.rm.getUnkCovarMtrxElmt(17, 17), 1e-10 * maxAbs(Qref));
}

template<>
template<>
void object::test<3>()
{
	set_test_name("Constraints: block and propagation equal the dense constrained Qxx");

	Chain chain(2, true);
	const auto &provider = chain.rm.getCovarianceProvider();
	ensure("provider", provider != nullptr);
	const Eigen::MatrixXd Qref = chain.referenceQxx();

	const std::vector<int> idx{0, 1, 20, 39};
	const Eigen::MatrixXd Q = provider->block(idx);
	double err = 0.0;
	for (int r = 0; r < 4; ++r)
		for (int c = 0; c < 4; ++c)
			err = std::max(err, std::abs(Q(r, c) - Qref(idx[r], idx[c])));
	ensure("block equals dense (err " + str(err) + ")", err < 1e-9 * maxAbs(Qref));

	// difference of unknowns 0 and 39, and a mixed function of 1 and 20
	TSparseMatrix J(2, chain.nUnk);
	J.insert(0, 0) = -1.0;
	J.insert(0, 39) = 1.0;
	J.insert(1, 1) = 0.5;
	J.insert(1, 20) = 2.0;
	J.makeCompressed();
	const Eigen::MatrixXd Jd(J);
	provider->setVarianceFactor(4.0);
	const Eigen::MatrixXd C = provider->propagate(J);
	const Eigen::MatrixXd Cref = 4.0 * Jd * Qref * Jd.transpose();
	const double errC = maxAbs(C - Cref);
	ensure("propagation equals dense (err " + str(errC) + ")", errC < 1e-9 * maxAbs(Cref));
	provider->setVarianceFactor(1.0);
}

template<>
template<>
void object::test<4>()
{
	set_test_name("Invalid requests throw");

	Chain chain(0, true);
	const auto &provider = chain.rm.getCovarianceProvider();
	ensure("provider", provider != nullptr);
	bool thrown = false;
	try
	{
		provider->block({0, chain.nUnk});
	}
	catch (const std::out_of_range &)
	{
		thrown = true;
	}
	ensure("index out of range", thrown);

	thrown = false;
	try
	{
		provider->propagate(TSparseMatrix(1, chain.nUnk + 1));
	}
	catch (const std::invalid_argument &)
	{
		thrown = true;
	}
	ensure("wrong number of columns", thrown);
	ensure_equals("empty block", provider->block({}).size(), 0);
}

template<>
template<>
void object::test<5>()
{
	set_test_name("Unit levelling chain: Qxx(i, j) = min(i, j) + 1");

	UnitChain chain;
	const int nUnk = chain.nUnk;
	const auto &provider = chain.rm.getCovarianceProvider();
	ensure("provider", provider != nullptr);
	ensure_equals("Qxx(0, 9) is not stored", chain.rm.getUnkCovarMtrxElmt(0, 9), 0.0);

	const Eigen::MatrixXd Q = provider->block({0, 9, 4});
	ensure_equals("Var(h0)", Q(0, 0), 1.0, 1e-12);
	ensure_equals("Var(h9)", Q(1, 1), 10.0, 1e-12);
	ensure_equals("Cov(h0, h9)", Q(0, 1), 1.0, 1e-12);
	ensure_equals("Cov(h9, h4)", Q(1, 2), 5.0, 1e-12);

	// Var(h9 - h1) = 10 + 2 - 2 * 2 = 8: the sum of the 8 differences between them
	TSparseMatrix J(1, nUnk);
	J.insert(0, 1) = -1.0;
	J.insert(0, 9) = 1.0;
	J.makeCompressed();
	ensure_equals("Var(h9 - h1)", provider->propagate(J)(0, 0), 8.0, 1e-12);
}

template<>
template<>
void object::test<6>()
{
	set_test_name("Unit levelling chain: diagonal blocks of a propagation, Var(h_i - h_j) = |i - j|");

	UnitChain chain;
	const int nUnk = chain.nUnk;
	const auto &provider = chain.rm.getCovarianceProvider();
	ensure("provider", provider != nullptr);

	// One row h_i - h_j for every i and j: its variance is the number of differences between the two heights, 0 for the empty row i = j.
	// The 100 rows are more than one pass through the factor takes.
	TSparseMatrix J(nUnk * nUnk, nUnk);
	for (int i = 0; i < nUnk; ++i)
		for (int j = 0; j < nUnk; ++j)
			if (i != j)
			{
				J.insert(i * nUnk + j, i) = 1.0;
				J.insert(i * nUnk + j, j) = -1.0;
			}
	J.makeCompressed();
	const auto variances = provider->propagateBlocks(J, 1);
	ensure_equals("one block per row", variances.size(), static_cast<size_t>(nUnk * nUnk));
	for (int i = 0; i < nUnk; ++i)
		for (int j = 0; j < nUnk; ++j)
			ensure_equals("Var(h" + std::to_string(i) + " - h" + std::to_string(j) + ")", variances[i * nUnk + j](0, 0), static_cast<double>(std::abs(i - j)), 1e-12);

	// blocks of two rows, (h9 - h1, h4) and (h0, h9): Cov(h9 - h1, h4) = Cov(h9, h4) - Cov(h1, h4) = 5 - 2 = 3
	TSparseMatrix J2(4, nUnk);
	J2.insert(0, 1) = -1.0;
	J2.insert(0, 9) = 1.0;
	J2.insert(1, 4) = 1.0;
	J2.insert(2, 0) = 1.0;
	J2.insert(3, 9) = 1.0;
	J2.makeCompressed();
	Eigen::MatrixXd first(2, 2), second(2, 2);
	first << 8.0, 3.0, 3.0, 5.0;
	second << 1.0, 1.0, 1.0, 10.0;
	provider->setVarianceFactor(4.0);
	const auto blocks = provider->propagateBlocks(J2, 2);
	provider->setVarianceFactor(1.0);
	ensure_equals("two blocks", blocks.size(), static_cast<size_t>(2));
	ensure("block (h9 - h1, h4) with the variance factor 4", maxAbs(blocks[0] - 4.0 * first) < 1e-12);
	ensure("block (h0, h9) with the variance factor 4", maxAbs(blocks[1] - 4.0 * second) < 1e-12);

	bool thrown = false;
	try
	{
		provider->propagateBlocks(J2, 3);
	}
	catch (const std::invalid_argument &)
	{
		thrown = true;
	}
	ensure("rows are not a multiple of the block size", thrown);

	thrown = false;
	try
	{
		provider->propagateBlocks(TSparseMatrix(2, nUnk + 1), 1);
	}
	catch (const std::invalid_argument &)
	{
		thrown = true;
	}
	ensure("wrong number of columns", thrown);
	ensure("no rows", provider->propagateBlocks(TSparseMatrix(0, nUnk), 3).empty());
}

template<>
template<>
void object::test<7>()
{
	set_test_name("Constraints: diagonal blocks of a propagation equal the dense constrained Qxx");

	Chain chain(2, true);
	const auto &provider = chain.rm.getCovarianceProvider();
	ensure("provider", provider != nullptr);
	const Eigen::MatrixXd Qref = chain.referenceQxx();

	// two blocks of two rows: differences and mixed functions of unknowns that are far apart
	TSparseMatrix J(4, chain.nUnk);
	J.insert(0, 0) = -1.0;
	J.insert(0, 39) = 1.0;
	J.insert(1, 1) = 0.5;
	J.insert(1, 20) = 2.0;
	J.insert(2, 5) = 1.0;
	J.insert(3, 12) = 3.0;
	J.insert(3, 30) = -1.0;
	J.makeCompressed();
	const Eigen::MatrixXd Jd(J);
	const Eigen::MatrixXd Cref = Jd * Qref * Jd.transpose();
	const auto blocks = provider->propagateBlocks(J, 2);
	ensure_equals("two blocks", blocks.size(), static_cast<size_t>(2));
	for (int b = 0; b < 2; ++b)
	{
		const double err = maxAbs(blocks[b] - Cref.block(2 * b, 2 * b, 2, 2));
		ensure("block " + std::to_string(b) + " equals dense (err " + str(err) + ")", err < 1e-9 * maxAbs(Cref));
	}
}
} // namespace tut
