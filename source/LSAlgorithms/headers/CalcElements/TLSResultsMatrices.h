/*
 * SPDX-FileCopyrightText: CERN
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SU_TLSResultsMatrices
#define SU_TLSResultsMatrices

#include <memory>
#include <stdexcept>
#include <utility>

#include <UEOIndices.h>

#include "Quad.h"
#include "TSparseMatrix.h"

class TCovarianceProvider;

#if USE_SERIALIZER
#	include <Serializer.hpp>
#endif // USE_SERIALIZER

/*!
	\ingroup CalcElements
	\brief Class for result matrices of a least squares calculation.
*/
#if USE_SERIALIZER
class TLSResultsMatrices : public Serializable
#else
class TLSResultsMatrices
#endif // USE_SERIALIZER
{
public:
	/*!@name Constructors / Destructor*/
	//@{

	/*! \brief Constructor
		\param[in] ueoi an object holding the number of unknowns, equations and observations,
	thus enabling the dimensioning of the matrices (set to zero)
	*/
	TLSResultsMatrices(UEOIndices ueoi);

	//! Destructor
	virtual ~TLSResultsMatrices() = default;
	//@}

	/*!@name Getting methods*/
	//@{
	/*!	\brief Returns an element of the solution vector
		\param[in] row the desired element's index
	*/
	TReal getSolutionVctrElmt(MatrixIndex row) const { return (*fSolutionVctr)(row); }

	/*!	\brief Returns an element of the residuals vector
		\param[in] row the desired element's index*/
	TReal getResidualsVctrElmt(MatrixIndex row) const { return (*fResidualsVctr)(row); }

	/*! \brief Returns an element of the diagonal of the residuals covariance matrix Qvv
		\param[in] row the desired element's index
		\throw std::runtime_error if the residuals covariance was not computed*/
	TReal getResCovarDiagElmt(MatrixIndex row) const { return (*getResCovarDiagByConst())(row); }

	/*! \brief Returns an element of the observations covariance matrix
		\param[in] row the desired element's row index
		\param[in] column the desired element's column index*/
	TReal getUnkCovarMtrxElmt(MatrixIndex row, MatrixIndex column) const { return (*fUnkCovarianceMtrx).coeff(row, column); }

	/*! \brief Returns a pointer to the Solution Vector	(vector content cannot be changed when receiving this pointer) */
	const TVector *getSolutionVectByConst() const noexcept { return fSolutionVctr.get(); }

	/*! \brief Returns a pointer to the Residuals Vector (vector content cannot be changed when receiving this pointer) */
	const TVector *getResidualsVectByConst() const noexcept { return fResidualsVctr.get(); }

	/*! \brief Returns a pointer to the diagonal of the residuals covariance matrix Qvv (vector content cannot be changed when receiving this pointer)
		\throw std::runtime_error if the residuals covariance was not computed */
	const TVector *getResCovarDiagByConst() const
	{
		if (!fResCovarComputed)
			throw std::runtime_error("The residuals covariance was not computed!");
		return fResCovarDiag.get();
	}

	/*! \brief Returns a pointer to the Z reliability vector diag(Qvv*Pv) (vector content cannot be changed when receiving this pointer)
		\throw std::runtime_error if the residuals covariance was not computed */
	const TVector *getZReliabilityVectByConst() const
	{
		if (!fResCovarComputed)
			throw std::runtime_error("The residuals covariance was not computed!");
		return fZReliability.get();
	}

	/*! \brief Returns true if the residuals covariance diagonal and the Z reliability vector were computed */
	bool isResCovarComputed() const noexcept { return fResCovarComputed; }

	/*! \brief Returns a pointer to the unknowns covariance matrix	(matrix content cannot be changed when receiving this pointer)*/
	const TSparseMatrix *getUnkCovarMtrxByConst() const noexcept { return fUnkCovarianceMtrx.get(); }
	/*! \brief Returns a pointer to the unknowns covariance matrix	(matrix content can be changed)*/
	TSparseMatrix *getUnkCovarMtrx() const noexcept { return fUnkCovarianceMtrx.get(); }

	/*! Returns the provider for Qxx entries outside the stored pattern, or nullptr if the factorization was not kept (TALSComputer::setKeepFactorization) */
	const std::shared_ptr<TCovarianceProvider> &getCovarianceProvider() const noexcept { return fCovarProvider; }

	/*! \brief Returns a pointer to the inverse of N1 (matrix content cannot be changed when receiving this pointer) */
	const TSparseMatrix *getInvN1MatrixByConst() const noexcept { return fInvN1Matrix.get(); }

	/*! \brief Returns a pointer to the normal matrix (matrix content cannot be changed when receiving this pointer) */
	const TSparseMatrix *getNormalMatrixByConst() const noexcept { return fNormalMatrix.get(); }

	/*! \brief Returns the squared sigma zero 	*/
	TReal getSigmaZero2() const { return fSigmaZero2; }

	/*! \brief Returns the sigma zero statistical lower limit	*/
	TReal getSigmaZeroLowLimit() const { return fSigmaZeroLowLimit; }

	/*! \brief Returns the sigma zero statistical upper limit	*/
	TReal getSigmaZeroUpLimit() const { return fSigmaZeroUpLimit; }

	//@}

	/*!@name Setting methods*/
	//@{
	/*! \brief Sets the sigma zero 	*/
	void setSigmaZero2(TReal s) { fSigmaZero2 = s; }

	/*! \brief Sets (by vector copy, i.e. operator =) the residuals covariance diagonal and the Z reliability vector and marks them as computed */
	void setResCovarDiag(TVector &qvvDiag, TVector &zReliability)
	{
		*fResCovarDiag = qvvDiag;
		*fZReliability = zReliability;
		fResCovarComputed = true;
	}

	/*! \brief Zeroes the residuals covariance diagonal and the Z reliability vector and marks them as not computed */
	void resetResCovarDiag()
	{
		fResCovarDiag->setZero();
		fZReliability->setZero();
		fResCovarComputed = false;
	}

	/*! \brief Sets (by matrix copy, i.e. operator =) the unknowns covariance matrix */
	void setUnkCovarMtrx(TSparseMatrix &matrix) { *fUnkCovarianceMtrx = matrix; }
	/*! \brief Takes over the unknowns covariance matrix without a copy */
	void setUnkCovarMtrx(TSparseMatrix &&matrix) { fUnkCovarianceMtrx->swap(matrix); }
	/*! Sets the provider for Qxx entries outside the stored pattern (nullptr to drop it) */
	void setCovarianceProvider(std::shared_ptr<TCovarianceProvider> provider) { fCovarProvider = std::move(provider); }

	/*!	\brief Sets (by matrix copy, i.e. operator =) the normal matrix, which is used to calculate the covariance matrices */
	void setInvN1Matrix(TSparseMatrix &matrix) { *fInvN1Matrix = matrix; }

	/*!	\brief Sets (by matrix copy, i.e. operator =) the normal matrix, which is used to calculate the covariance matrices */
	void setNormalMatrix(TSparseMatrix &matrix) { *fNormalMatrix = matrix; }

	/*!	\brief Sets (by vector copy, i.e. operator =) the solution vector 	*/
	void setSolutionVect(TVector &vect) { *fSolutionVctr = vect; }

	/*!	\brief Sets (by vector copy, i.e. operator =) the residues vector 	*/
	void setResidualsVect(TVector &vect) { *fResidualsVctr = vect; }

	/*!	\brief Sets the sigma zero statistical upper and lower limits 	*/
	void setSigmaZeroLimits(TReal loLimit, TReal upLimit)
	{
		fSigmaZeroLowLimit = loLimit;
		fSigmaZeroUpLimit = upLimit;
	}
	//@}

	/*!@name Other methods*/
	//@{
	/*!	\brief Saves all the matrices elements in a file 	*/
	void saveMatricesToFile(int nbIter) const;

#if USE_SERIALIZER
	// Inherited via Serializable
	virtual void serialize(ObjectSerializer &obj) const override;
#endif // USE_SERIALIZER
	//@}

private:
	std::unique_ptr<TVector> fSolutionVctr; /*!< vector (u x 1) containing the calculated parameters */
	std::unique_ptr<TVector> fResidualsVctr; /*!< vector (o x 1) containing the calculated residues on observations */
	std::unique_ptr<TVector> fResCovarDiag; /*!< vector (o x 1) containing the diagonal of Qvv, the residuals covariance matrix */
	std::unique_ptr<TVector> fZReliability; /*!< vector (o x 1) containing the Z reliability numbers diag(Qvv*Pv) */
	bool fResCovarComputed = false; /*!< true if fResCovarDiag and fZReliability hold computed values */
	std::unique_ptr<TSparseMatrix> fUnkCovarianceMtrx; /*!< Qxx matrix (u x u) containing the variances and covariances for unknowns */
	std::unique_ptr<TSparseMatrix> fInvN1Matrix; /*!< invN1 matrix (eq x eq) is the inverse of the matrix N1 = B*Pv^-1*BT */
	std::shared_ptr<TCovarianceProvider> fCovarProvider; /*!< on-demand Qxx entries from the kept factorization, nullptr if not kept */
	std::unique_ptr<TSparseMatrix> fNormalMatrix; /*!< N matrix (u+nConstr x u+nConstr) is the normal matrix (extended with the constraints if there are some) */

	TReal fSigmaZero2; /*!< calculated "average variance" on residues */
	TReal fSigmaZeroLowLimit;
	TReal fSigmaZeroUpLimit;
};

#endif
