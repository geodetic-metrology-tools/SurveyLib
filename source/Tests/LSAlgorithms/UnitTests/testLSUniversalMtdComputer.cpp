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
} // namespace tut
