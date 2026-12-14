/*
 * SPDX-FileCopyrightText: CERN
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SU_TCOVARIANCE_PROVIDER
#define SU_TCOVARIANCE_PROVIDER

#if _MSC_VER >= 1000
#	pragma once
#endif // _MSC_VER >= 1000

#include <memory>
#include <vector>

#include <Eigen/Sparse>
#include <Eigen/SparseCholesky>

#include "TSparseMatrix.h"

/*!
\ingroup CalcElements

\brief Computes entries of the unknowns covariance matrix Qxx on demand, from the kept LDLT factorization of the normal matrix.

The sparse solver only computes Qxx on the pattern of the Cholesky factor (Takahashi selected inverse). Covariances between unknowns
that are far apart in the network (e.g. two distant points and the frame parameters between them) are not in that pattern.
This class keeps the factorization and computes any block Qxx(J, J) with one forward substitution per unknown in J:

  Qxx = N2^{-1} - X * Sc^{-1} * X^T,  N2^{-1} = D * Ns^{-1} * D

with Ns = D * N2 * D the symmetrically scaled normal matrix that was factorized, and X, Sc^{-1} the Schur complement data of the
constraints (empty without constraints). All results are multiplied by the variance factor (1 by default), so the caller can apply
the same sigma0^2 scaling as to the stored Qxx.

Only valid for the parameters of the final iteration: it must be dropped as soon as the parameters change.
*/
class TCovarianceProvider
{
public:
	/*! Constructor
	\param ldlt factorization of the scaled normal matrix Ns = D * N2 * D (ownership is taken)
	\param scaling the diagonal of D
	\param X N2^{-1} * A2^T (nbUnk x nbCnstr), empty without constraints
	\param ScInv inverse of the Schur complement A2 * X (nbCnstr x nbCnstr), empty without constraints */
	TCovarianceProvider(std::unique_ptr<Eigen::SimplicialLDLT<TSparseMatrix>> ldlt, TVector scaling, TDenseMatrix X = TDenseMatrix(), TDenseMatrix ScInv = TDenseMatrix());

	/*! Number of unknowns */
	int size() const { return static_cast<int>(fScaling.size()); }

	/*! Returns the block Qxx(unknowns, unknowns), times the variance factor. Throws std::out_of_range for an invalid index. */
	TDenseMatrix block(const std::vector<int> &unknowns) const;

	/*! Returns J * Qxx * J^T, times the variance factor, using only the non-zero columns of J (J has one column per unknown).
	Throws std::invalid_argument if J does not have size() columns. */
	TDenseMatrix propagate(const TSparseMatrix &J) const;

	/*! Returns the diagonal blocks of J * Qxx * J^T, times the variance factor: block i belongs to the rows
	[i * blockSize, (i + 1) * blockSize) of J. The forward substitutions of about 96 rows of J share one pass through the factor.
	Throws std::invalid_argument if J does not have size() columns or its number of rows is not a multiple of blockSize. */
	std::vector<TDenseMatrix> propagateBlocks(const TSparseMatrix &J, int blockSize) const;

	/*! Sets the factor applied to all results (e.g. sigma0^2 a posteriori) */
	void setVarianceFactor(double factor) { fVarianceFactor = factor; }

	/*! Returns the factor applied to all results */
	double getVarianceFactor() const { return fVarianceFactor; }

private:
	/*! Returns B^T * Ns^{-1} * B for the matrix B (size() x nbCols) with the given non-zero entries */
	TDenseMatrix scaledNormalInverseForm(const std::vector<Eigen::Triplet<double>> &entries, int nbCols) const;

	/*! Forward substitution L * W = P * B of all columns in one pass through L. W is row-major with nbCols columns and holds the rows
	from position start of the elimination order on. reached flags the rows with non-zeros: those of P * B on input, those of W on output. */
	void forwardSubstitution(double *W, std::vector<char> &reached, int start, int nbCols) const;

	/*! Position of an unknown in the elimination order of the factorization */
	int position(int unknown) const;

	std::unique_ptr<Eigen::SimplicialLDLT<TSparseMatrix>> fLDLT;
	TVector fInvDl; ///< inverse of the diagonal of the factorization
	TVector fScaling;
	TDenseMatrix fX;
	TDenseMatrix fScInv;
	double fVarianceFactor = 1.0;
};

#endif
