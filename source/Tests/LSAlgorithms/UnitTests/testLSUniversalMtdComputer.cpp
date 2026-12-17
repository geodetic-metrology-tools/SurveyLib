// SPDX-FileCopyrightText: CERN
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <stdexcept>

#include <Eigen/Dense>

#include <tut/tut.hpp>

#include <TLSInputMatrices.h>
#include <TLSResultsMatrices.h>
#include <TLSUniversalMtdComputer.h>
#include <UEOIndices.h>

namespace tut
{
struct test_LSUniversalMtdComputer
{
};
typedef test_group<test_LSUniversalMtdComputer> factory;
typedef factory::object object;
} // namespace tut

namespace
{
tut::factory tf("Test LSUniversalMtdComputer");

/*
	Mean of the observations l = (1, 3) with unit weights and x0 = 0: A = (1, 1)^T, B = -I, W = x0 - l = (-1, -3).
	dx = 2, v = A*dx + W = (1, -1), Qvv = I - A*(A^T*A)^-1*A^T = I - J/2, so diag(Qvv) = diag(Qvv*Pv) = (0.5, 0.5).
*/
void solveMean(bool computeResCovariance, TLSResultsMatrices &rm)
{
	TLSInputMatrices im;
	im.initMatrices(UEOIndices(1, 2, 2, 0));
	im.addWeightMtrxBlock(0, Eigen::Matrix2d::Identity());
	im.setSecondDgnMtrxToMinusIdentity();
	im.addFirstDgnMtrxElement(0, 0, 1.0);
	im.addFirstDgnMtrxElement(1, 0, 1.0);
	im.setMisclosureVectorElement(0, -1.0);
	im.setMisclosureVectorElement(1, -3.0);
	im.finalizeMatrices();

	TLSUniversalMtdComputer computer;
	computer.setComputeResCovariance(computeResCovariance);
	tut::ensure("computeResults", computer.computeResults(&im, &rm));
	tut::ensure("calcResidusAndVarCovMatrix", computer.calcResidusAndVarCovMatrix(&im, &rm));
	tut::ensure_equals("v0", rm.getResidualsVctrElmt(0), 1.0, 1e-12);
	tut::ensure_equals("v1", rm.getResidualsVctrElmt(1), -1.0, 1e-12);
}
} // namespace

namespace tut
{
template<>
template<>
void object::test<1>()
{
	set_test_name("Qvv is computed by default");

	ensure("default", TLSUniversalMtdComputer().getComputeResCovariance());
	TLSResultsMatrices rm(UEOIndices(1, 2, 2, 0));
	solveMean(true, rm);
	ensure("computed", rm.isResCovarComputed());
	ensure_equals("Qvv(0,0)", rm.getResCovarDiagElmt(0), 0.5, 1e-12);
	ensure_equals("Qvv(1,1)", rm.getResCovarDiagElmt(1), 0.5, 1e-12);
	ensure_equals("z0", (*rm.getZReliabilityVectByConst())(0), 0.5, 1e-12);
	ensure_equals("z1", (*rm.getZReliabilityVectByConst())(1), 0.5, 1e-12);
}

template<>
template<>
void object::test<2>()
{
	set_test_name("Qvv not computed: reading it throws");

	TLSResultsMatrices rm(UEOIndices(1, 2, 2, 0));
	solveMean(false, rm);
	ensure_not("computed", rm.isResCovarComputed());
	bool thrown = false;
	try
	{
		rm.getResCovarDiagElmt(0);
	}
	catch (const std::runtime_error &)
	{
		thrown = true;
	}
	ensure("diag throws", thrown);
	thrown = false;
	try
	{
		rm.getZReliabilityVectByConst();
	}
	catch (const std::runtime_error &)
	{
		thrown = true;
	}
	ensure("z throws", thrown);
}

template<>
template<>
void object::test<3>()
{
	set_test_name("Qvv of a levelling loop");

	/*
		Heights h1, h2 above the fixed h0 = 0, observed h1 - h0 = 1, h2 - h1 = 1, h0 - h2 = -5 with unit weights, x0 = 0.
		The loop misclosure -3 is shared equally: v = (1, 1, 1), h = (2, 4), and Qvv = J/3, so diag(Qvv) = 1/3.
	*/
	TLSInputMatrices im;
	im.initMatrices(UEOIndices(2, 3, 3, 0));
	im.addWeightMtrxBlock(0, Eigen::Matrix3d::Identity());
	im.setSecondDgnMtrxToMinusIdentity();
	im.addFirstDgnMtrxElement(0, 0, 1.0);
	im.addFirstDgnMtrxElement(1, 0, -1.0);
	im.addFirstDgnMtrxElement(1, 1, 1.0);
	im.addFirstDgnMtrxElement(2, 1, -1.0);
	im.setMisclosureVectorElement(0, -1.0);
	im.setMisclosureVectorElement(1, -1.0);
	im.setMisclosureVectorElement(2, 5.0);
	im.finalizeMatrices();

	TLSResultsMatrices rm(UEOIndices(2, 3, 3, 0));
	TLSUniversalMtdComputer computer;
	ensure("computeResults", computer.computeResults(&im, &rm));
	ensure("calcResidusAndVarCovMatrix", computer.calcResidusAndVarCovMatrix(&im, &rm));
	ensure_equals("h1", (*rm.getSolutionVectByConst())(0), 2.0, 1e-12);
	ensure_equals("h2", (*rm.getSolutionVectByConst())(1), 4.0, 1e-12);
	for (int i = 0; i < 3; ++i)
	{
		ensure_equals("v", rm.getResidualsVctrElmt(i), 1.0, 1e-12);
		ensure_equals("Qvv", rm.getResCovarDiagElmt(i), 1.0 / 3.0, 1e-12);
		ensure_equals("z", (*rm.getZReliabilityVectByConst())(i), 1.0 / 3.0, 1e-12);
	}
	ensure_equals("Qxx(0,0)", rm.getUnkCovarMtrxElmt(0, 0), 2.0 / 3.0, 1e-12);
	ensure_equals("Qxx(1,0)", rm.getUnkCovarMtrxElmt(1, 0), 1.0 / 3.0, 1e-12);
	ensure_equals("Qxx(0,1)", rm.getUnkCovarMtrxElmt(0, 1), 1.0 / 3.0, 1e-12);
	ensure_equals("Qxx(1,1)", rm.getUnkCovarMtrxElmt(1, 1), 2.0 / 3.0, 1e-12);
}

template<>
template<>
void object::test<4>()
{
	set_test_name("Qvv with two observations in one equation");

	/*
		x = l1 + l2 and x = l3 with l = (1, 2, 6), unit weights, x0 = 0: A = (1, 1)^T, B = (-1 -1 0; 0 0 -1), W = (-3, -6).
		The only condition l1 + l2 - l3 = 0 has the misclosure -3, shared equally: v = (1, 1, -1), x = 5.
		Each residual is a third of the misclosure, whose variance is 3, so diag(Qvv) = 1/3.
	*/
	TLSInputMatrices im;
	im.initMatrices(UEOIndices(1, 2, 3, 0));
	im.addWeightMtrxBlock(0, Eigen::Matrix3d::Identity());
	im.addSecondDgnMtrxBlock(0, 0, Eigen::RowVector2d(-1.0, -1.0));
	im.addSecondDgnMtrxBlock(1, 2, Eigen::MatrixXd::Constant(1, 1, -1.0));
	im.addFirstDgnMtrxElement(0, 0, 1.0);
	im.addFirstDgnMtrxElement(1, 0, 1.0);
	im.setMisclosureVectorElement(0, -3.0);
	im.setMisclosureVectorElement(1, -6.0);
	im.finalizeMatrices();
	ensure_not("B is not block-diagonal", im.getSecondDgnBlockDiagStatus());

	TLSResultsMatrices rm(UEOIndices(1, 2, 3, 0));
	TLSUniversalMtdComputer computer;
	ensure("computeResults", computer.computeResults(&im, &rm));
	ensure("calcResidusAndVarCovMatrix", computer.calcResidusAndVarCovMatrix(&im, &rm));
	ensure_equals("x", (*rm.getSolutionVectByConst())(0), 5.0, 1e-12);
	ensure_equals("v0", rm.getResidualsVctrElmt(0), 1.0, 1e-12);
	ensure_equals("v1", rm.getResidualsVctrElmt(1), 1.0, 1e-12);
	ensure_equals("v2", rm.getResidualsVctrElmt(2), -1.0, 1e-12);
	for (int i = 0; i < 3; ++i)
	{
		ensure_equals("Qvv", rm.getResCovarDiagElmt(i), 1.0 / 3.0, 1e-12);
		ensure_equals("z", (*rm.getZReliabilityVectByConst())(i), 1.0 / 3.0, 1e-12);
	}
}
} // namespace tut
