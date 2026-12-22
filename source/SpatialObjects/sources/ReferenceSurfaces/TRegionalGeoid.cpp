// SPDX-FileCopyrightText: CERN
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "TRegionalGeoid.h"
#include <TNotInGeoidGridException.h>
#include <cmath>
#include <cpl_error.h>

#include "TReferenceEllipsoid.h"

namespace
{
class ScopedQuietErrorHandler
{
public:
	ScopedQuietErrorHandler() { CPLPushErrorHandler(CPLQuietErrorHandler); }
	~ScopedQuietErrorHandler() { CPLPopErrorHandler(); }

	ScopedQuietErrorHandler(const ScopedQuietErrorHandler &) = delete;
	ScopedQuietErrorHandler &operator=(const ScopedQuietErrorHandler &) = delete;
};
} // namespace

TRegionalGeoid::TRegionalGeoid(const std::string &name,
	const TRefSystemFactory::EGeoid &geoidId,
	TAReferenceFrame *def,
	TReferenceEllipsoid *ell,
	TAReferenceFrame *calc,
	const std::string &pathToFile,
	const int &epsgCode,
	const GDALRIOResampleAlg &interpolationMethod) :
	TAGeoidModel(name, geoidId, def, ell, calc), fPathToFile(pathToFile), fEPSGCode(epsgCode), fInterpolationMethod(interpolationMethod)
{
	// The SRS of the grid is given by the EPSG code. Traditional GIS order (longitude, latitude), as returned by the GDAL raster drivers
	fGeoidSRS.importFromEPSG(fEPSGCode);
	fGeoidSRS.SetAxisMappingStrategy(OAMS_TRADITIONAL_GIS_ORDER);

	// The grid file may be provided later through setPathToFile (e.g. custom geoid registered in the factory)
	if (!fPathToFile.empty())
		fGDALDataset = openGDALDataset(fPathToFile);
}

TRegionalGeoid::~TRegionalGeoid()
{
}

TLength TRegionalGeoid::getN(const TSpatialPosition &sp) const
{
	if (!fGDALDataset)
	{
		throw std::invalid_argument("No grid file defined for geoid " + fName);
	}

	// deep copy of TSpatialPosition transformed in same reference frame as the geoid Calculation Reference Frame
	TSpatialPosition spos = getSpatialPositionInRefFrame(sp, fCalcRFPtr);

	double x = 0.0, y = 0.0;
	// Some drivers (e.g. ESRI ASCII grid without .prj) neither store an SRS nor accept SetSpatialRef on a read-only dataset:
	// the SRS given by the EPSG code is then used
	const OGRSpatialReference *geoidSRS = fGDALDataset->GetSpatialRef();
	if (!geoidSRS)
		geoidSRS = &fGeoidSRS;

	if (!getXAndYFromSpatialPosition(spos, x, y, *geoidSRS))
	{
		throw std::invalid_argument("Impossible to extract geoid height: Be sure to work with geographic coordinates");
	}

	const TReal geoidHeight = interpolateGeoidHeight(x, y, *geoidSRS, spos);
	return TLength(geoidHeight);
}

TAngle TRegionalGeoid::getEta(const TSpatialPosition &sp) const
{
	TAngle phiSp = sp.getCoordinates(TCoordSysFactory::kGeodetic).getPhiEllipsoid();
	TAngle lambdaSp = sp.getCoordinates(TCoordSysFactory::kGeodetic).getLambdaEllipsoid();
	TLength hSp = sp.getCoordinates(TCoordSysFactory::kGeodetic).getH();

	TAngle delta(0.0001, TAngle::kDeciDegs);

	// deep copy of TSpatialPosition transformed in same reference frame as the geoid CalculationRF
	// used to interpolate the slope
	TSpatialPosition sposEast = getSpatialPositionInRefFrame(sp, fCalcRFPtr);
	TSpatialPosition sposWest = getSpatialPositionInRefFrame(sp, fCalcRFPtr);

	TPositionVector pv(TCoordSysFactory::kGeodetic);
	pv.setPhiEllipsoid(phiSp);
	pv.setLambdaEllipsoid(lambdaSp + delta);
	pv.setH(hSp);
	sposEast.setCoordinates(pv);

	pv.setLambdaEllipsoid(lambdaSp - delta);
	sposWest.setCoordinates(pv);
	try
	{
		TReal nEast = getN(sposEast);
		TReal nWest = getN(sposWest);

		double dLonRad = 2.0 * delta.getRadiansValue();
		double dNdLambda = (nEast - nWest) / dLonRad;

		// Calculate Eta in radians
		// Featherstone, W. E. (1999, November). The use and abuse of vertical deflections. In Sixth South East Asian Surveyors’ Congress Fremantle (Vol. 6, pp. 1-12).
		// equation 4
		double eta_rad = -dNdLambda / (fDefEllPtr->getNu(phiSp) * cos(phiSp.getRadiansValue()));
		return TAngle(eta_rad, TAngle::kRadians);
	}
	catch (const std::exception &)
	{
		std::stringstream ss = generateNotInGeoidGridMessage("getEta", sp);
		throw TNotInGeoidGridException(ss.str());
	}
}

TAngle TRegionalGeoid::getXi(const TSpatialPosition &sp) const
{
	TAngle phiSp = sp.getCoordinates(TCoordSysFactory::kGeodetic).getPhiEllipsoid();
	TAngle lambdaSp = sp.getCoordinates(TCoordSysFactory::kGeodetic).getLambdaEllipsoid();
	TLength hSp = sp.getCoordinates(TCoordSysFactory::kGeodetic).getH();

	TAngle delta(0.0001, TAngle::kDeciDegs);

	TSpatialPosition sposNorth = getSpatialPositionInRefFrame(sp, fCalcRFPtr);
	TSpatialPosition sposSouth = getSpatialPositionInRefFrame(sp, fCalcRFPtr);

	TPositionVector pv(TCoordSysFactory::kGeodetic);
	pv.setPhiEllipsoid(phiSp + delta);
	pv.setLambdaEllipsoid(lambdaSp);
	pv.setH(hSp);
	sposNorth.setCoordinates(pv);

	pv.setPhiEllipsoid(phiSp - delta);
	sposSouth.setCoordinates(pv);

	try
	{
		// Central difference for dN/dPhi
		TReal nNorth = getN(sposNorth);
		TReal nSouth = getN(sposSouth);

		double dLatRad = 2.0 * delta.getRadiansValue();
		double dNdPhi = (nNorth - nSouth) / dLatRad;	

		// Calculate Xi in radians
		// Featherstone, W. E. (1999, November). The use and abuse of vertical deflections. In Sixth South East Asian Surveyors’ Congress Fremantle (Vol. 6, pp. 1-12).
		// equation 3
		double xiRad = -dNdPhi / fDefEllPtr->getRho(phiSp);

		return TAngle(xiRad, TAngle::kRadians);
	}
	catch (const std::exception &)
	{
		std::stringstream ss = generateNotInGeoidGridMessage("getXi", sp);
		throw TNotInGeoidGridException(ss.str());
	}
}

TAngle TRegionalGeoid::getDAlpha(const TSpatialPosition &sp, const TAngle &latitude) const
{
	// deep copy of TSpatialPosition transformed in the calculation RF
	TSpatialPosition position = getSpatialPositionInRefFrame(sp, fCalcRFPtr);

	TAngle fDAlphaValue;

	fDAlphaValue.setRadiansValue(std::numeric_limits<TReal>::quiet_NaN());
	fDAlphaValue = computeLaplaceCorrection(position, latitude);
	if (isnan(fDAlphaValue.getRadiansValue()))
	{
		std::stringstream ss = generateNotInGeoidGridMessage("getDAlpha", position);
		throw TNotInGeoidGridException(ss.str());
	}
	return fDAlphaValue;
}

GDALDatasetUniquePtr TRegionalGeoid::openGDALDataset(const std::string &pathToFile) const
{
	GDALAllRegister();
	GDALDatasetUniquePtr dataset(GDALDataset::Open(pathToFile.c_str(), GA_ReadOnly));

	if (!dataset)
	{
		throw std::invalid_argument("GDAL error: Unable to open geoid file : " + pathToFile);
	}
	else
	{
		dataset->SetSpatialRef(&fGeoidSRS); // copied by GDAL (ignored by some drivers, see getN)
		return dataset;
	}
}

TReal TRegionalGeoid::interpolateGeoidHeight(double x, double y, const OGRSpatialReference &geoidSRS, const TSpatialPosition &spos) const
{
	GDALRasterBand *band = fGDALDataset->GetRasterBand(1);
	if (!band)
	{
		throw std::runtime_error("No raster band available in geoid dataset" + fName);
	}

	ScopedQuietErrorHandler quietGuard;
	CPLErrorReset();

	double geoidHeight = 0.0;
	CPLErr err = CE_None;

	// The axis order of the geoid grid is determined by the axis mapping strategy of the geoid SRS.
	// If it is OAMS_TRADITIONAL_GIS_ORDER, the order is (longitude, latitude) or (x, y).
	// If it is OAMS_AUTHORITY_COMPLIANT, the order is determined by the authority and can be (latitude, longitude) or (y, x)
	if (geoidSRS.GetAxisMappingStrategy() == OAMS_TRADITIONAL_GIS_ORDER)
	{
		err = band->InterpolateAtGeolocation(x, y, &geoidSRS, fInterpolationMethod, &geoidHeight);
	}
	else
	{
		err = band->InterpolateAtGeolocation(y, x, &geoidSRS, fInterpolationMethod, &geoidHeight);
	}

	if (err != CE_None || std::isnan(geoidHeight))
	{
		std::stringstream ss = generateNotInGeoidGridMessage("getN", spos);
		if (err != CE_None)
		{
			const char *gdalMsg = CPLGetLastErrorMsg();
			if (gdalMsg && gdalMsg[0] != '\0')
			{
				ss << " GDAL error: " << gdalMsg;
			}
		}
		else
		{
			ss << " Interpolated geoid height is NaN (NoData).";
		}
		throw TNotInGeoidGridException(ss.str());
	}

	return geoidHeight;
}

bool TRegionalGeoid::getXAndYFromSpatialPosition(const TSpatialPosition &sp, TReal &x, TReal &y, const OGRSpatialReference &geoidSRS) const
{
	if (geoidSRS.IsGeographic())
	{
		x = sp.getCoordinates(TCoordSysFactory::kGeodetic).getLambdaEllipsoid().getDeciDegsValue();
		if (x > 180.0)
		{
			x -= 360.0;
		}
		y = sp.getCoordinates(TCoordSysFactory::kGeodetic).getPhiEllipsoid().getDeciDegsValue();
		if (y > 180.0)
		{
			y -= 360.0;
		}
		return true;
	}
	else
	{
		return false;
	}
}

std::stringstream TRegionalGeoid::generateNotInGeoidGridMessage(const std::string &functionCalled, const TSpatialPosition &position) const
{
	std::stringstream ss;
	ss << "TNotInGeoidGridException: " << functionCalled << " function problem with coordinate ";
	ss << "(" << position.getCoordinates(TCoordSysFactory::k3DCartesian).getX().getMetresValue() << ","
	   << position.getCoordinates(TCoordSysFactory::k3DCartesian).getY().getMetresValue() << ","
	   << position.getCoordinates(TCoordSysFactory::k3DCartesian).getZ().getMetresValue() << ").";
	return ss;
}

void TRegionalGeoid::setPathToFile(const std::string &pathToFile)
{
	fGDALDataset = openGDALDataset(pathToFile);
	fPathToFile = pathToFile;
}
