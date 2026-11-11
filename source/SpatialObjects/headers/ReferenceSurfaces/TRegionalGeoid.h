/*
 * SPDX-FileCopyrightText: CERN
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

//  TRegionalGeoid.h

/** Grid defined to model a regional geoid (or quasi-geoid).
	A regional geoid is a geoid model defined for a specific region, and is based on a grid of values (geoidal height or height anomaly).
	Values are given with respect to a reference ellipsoid
	Values are interpolated to obtain the geoid parameters at any given point within the region.

	Concrete Class derived from TAGeoidModel.


	Patterns:

*/
//////////////////////////////////////////////////////////////////////

#ifndef REGIONAL_GEOID
#define REGIONAL_GEOID

#include <gdal_raster_cpp.h>
#include <ogr_spatialref.h>

#include "TAGeoidModel.h"

/*! \ingroup spatialobjects
	@{*/

//! Concrete Class derived from TAGeidModel
class TRegionalGeoid : public TAGeoidModel
{
public:
	/**@name Constructors and Destructors */
	//@{
	/// default constructor
	TRegionalGeoid();

	/// Constructor taking the name, the definition reference frame and ellipsoid, the calculation reference frame and the path to the geoid grid file, the EPSG code of the geoid grid and the interpolation method to be used
	TRegionalGeoid(const std::string &name,
		const TRefSystemFactory::EGeoid &geoidId,
		TAReferenceFrame *def,
		TReferenceEllipsoid *ell,
		TAReferenceFrame *calc,
		const std::string &pathToFile,
		const int &epsgCode = 4937, //ETRS89
		const GDALRIOResampleAlg &interpolationMethod = GRIORA_Bilinear);

	/// Destructor
	virtual ~TRegionalGeoid();
	//@}

	/**@name Member Functions */
	//@{
	/// Returns the geoidal undulation (geoidal height) at the given Point's position
	virtual TLength getN(const TSpatialPosition &) const;

	/// Returns the deflection of the vertical in the prime vertical at the given Point's position (Pizzeti correction, i.e. at the geoid level)
	virtual TAngle getEta(const TSpatialPosition &) const;

	/// Returns the deflection of the vertical in the meridian at the given Point's position (Pizzeti correction, i.e. at the geoid level)
	virtual TAngle getXi(const TSpatialPosition &) const;

	/// Returns the Laplace correction at the given Point's position (phi is given)
	virtual TAngle getDAlpha(const TSpatialPosition &, const TAngle &) const override;

	/// Set the path to the geoid grid file
	void setPathToFile(const std::string &pathToFile);
	//@}

private:
	/**@name Private Functions */
	//@{

	GDALDatasetUniquePtr openGDALDataset(const std::string &pathToFile) const;

	/*! Interpolate the geoid height from the raster band and throw TNotInGeoidGridException on failure or NoData */
	TReal interpolateGeoidHeight(double x, double y, const OGRSpatialReference &geoidSRS, const TSpatialPosition &spos) const;

	bool getXAndYFromSpatialPosition(const TSpatialPosition &sp, TReal &x, TReal &y, const OGRSpatialReference &geoidSRS) const;

	/*!Generate message for the NotInGeoidGridException*/
	std::stringstream generateNotInGeoidGridMessage(const std::string &functionCalled, const TSpatialPosition &position) const;

	//@}

	/**@name Member Attributes */
	//@{
	std::string fPathToFile; /*! path to the geoid grid file */
	GDALDatasetUniquePtr fGDALDataset = nullptr; /*! GDAL dataset for the geoid grid */

	int fEPSGCode = 4937; /*! EPSG code of the geoid grid. 4937 (ETRS89 3D geographic) is default value  */
	OGRSpatialReference fGeoidSRS; /*! SRS of the geoid grid, built from fEPSGCode (not read from the file: some formats, e.g. ESRI ASCII grids, have none) */
	GDALRIOResampleAlg fInterpolationMethod = GRIORA_Bilinear; /*! Prefered interpolation method*/
	//@}
};

#endif // CERN_FCC_GEOID
