set(SurveyMain_Tests
	${CMAKE_CURRENT_LIST_DIR}/main.cpp
)

set(SpatialObjects_SOURCES
	${CMAKE_CURRENT_LIST_DIR}/SpatialObjects/UnitTests/testTAngle.cpp
	${CMAKE_CURRENT_LIST_DIR}/SpatialObjects/UnitTests/testTMatrix.cpp
	${CMAKE_CURRENT_LIST_DIR}/SpatialObjects/UnitTests/testQuadSupport.cpp
	${CMAKE_CURRENT_LIST_DIR}/SpatialObjects/UnitTests/testTransformations.cpp
	${CMAKE_CURRENT_LIST_DIR}/SpatialObjects/UnitTests/testTLV95Transformation.cpp
	${CMAKE_CURRENT_LIST_DIR}/SpatialObjects/UnitTests/testTLV03Transformation.cpp
	${CMAKE_CURRENT_LIST_DIR}/SpatialObjects/UnitTests/testTRGF93Transformation.cpp
	${CMAKE_CURRENT_LIST_DIR}/SpatialObjects/UnitTests/testTLambert93Transformation.cpp
	${CMAKE_CURRENT_LIST_DIR}/SpatialObjects/UnitTests/testTRefFrameInfo.cpp
	${CMAKE_CURRENT_LIST_DIR}/SpatialObjects/UnitTests/testTrfTransformation.cpp
	${CMAKE_CURRENT_LIST_DIR}/SpatialObjects/UnitTests/testTCernGridGeoid.cpp
	${CMAKE_CURRENT_LIST_DIR}/SpatialObjects/UnitTests/testAllTransformations.cpp
	${CMAKE_CURRENT_LIST_DIR}/SpatialObjects/UnitTests/testTCoordSysInfo.cpp
	${CMAKE_CURRENT_LIST_DIR}/SpatialObjects/UnitTests/testLocalSystems.cpp
	${CMAKE_CURRENT_LIST_DIR}/SpatialObjects/UnitTests/testTGeodetic2Mercator.cpp
	${CMAKE_CURRENT_LIST_DIR}/SpatialObjects/UnitTests/testTransformationWithCADmatrix.cpp
	${CMAKE_CURRENT_LIST_DIR}/SpatialObjects/UnitTests/testCustomGeoidTransformation.cpp
#	${CMAKE_CURRENT_LIST_DIR}/SpatialObjects/UnitTests/testTRegionalGeoid.cpp
)

set(LSAlgorithms_SOURCES
	${CMAKE_CURRENT_LIST_DIR}/LSAlgorithms/UnitTests/testBestFitRotation.cpp
)

set(SurveyLibDLLTests_SOURCES
	${CMAKE_CURRENT_LIST_DIR}/SpatialObjects/SurveyLibDllTest/testSurveyLibDLL.cpp
)

set(ProjectFrameworkTests_SOURCES
	${CMAKE_CURRENT_LIST_DIR}/ProjectFramework/UnitTests/testTPointFormat.cpp
)

set(PluginsTests_SOURCES
	${CMAKE_CURRENT_LIST_DIR}/Plugins/testLogs.cpp
	${CMAKE_CURRENT_LIST_DIR}/Plugins/testShareablePoints.cpp
)

set(ToolsTests_SOURCES
	${CMAKE_CURRENT_LIST_DIR}/Tools/testFileUtils.cpp
	${CMAKE_CURRENT_LIST_DIR}/Tools/testSimpleTimer.cpp
	${CMAKE_CURRENT_LIST_DIR}/Tools/testStringManager.cpp
)

set( CSGeoDLLTests_SOURCES
	${CMAKE_CURRENT_LIST_DIR}/CSGeoDLLTests/sources/testDLL.cpp
	${CMAKE_CURRENT_LIST_DIR}/CSGeoDLLTests/sources/testPlainTransform.cpp
	${CMAKE_CURRENT_LIST_DIR}/CSGeoDLLTests/sources/testTOptionsCheck.cpp	
)

add_executable(UnitTests
	${SurveyMain_Tests}
	${SpatialObjects_SOURCES}
	${LSAlgorithms_SOURCES}
	${SurveyLibDLLTests_SOURCES}
	${ProjectFrameworkTests_SOURCES}
	${PluginsTests_SOURCES}
	${ToolsTests_SOURCES}
	${CSGeoDLLTests_SOURCES}
)
target_include_directories(UnitTests PRIVATE
	# TUT
	${TUT_INCLUDE_PATH}
	# SurveyLib
	${SURVEYLIB_ROOT}/source/SpatialObjects/headers/MathematicalConcepts
	${SURVEYLIB_ROOT}/source/SpatialObjects/headers/SpatialSystems
	${SURVEYLIB_ROOT}/source/SpatialObjects/headers/ShortestPath
	${SURVEYLIB_ROOT}/source/SpatialObjects/headers/SpatialObj
	${SURVEYLIB_ROOT}/source/SpatialObjects/headers/ReferenceSurfaces
	${SURVEYLIB_ROOT}/source/SpatialObjects/headers/AffineTransformations
	${SURVEYLIB_ROOT}/source/LSAlgorithms/headers/CalcAlternatives
	${SURVEYLIB_ROOT}/source/SpatialObjects/headers/RefFrameTransformations
	${SURVEYLIB_ROOT}/source/ProjectFramework/headers/Converters
	${SURVEYLIB_ROOT}/source/ProjectFramework/headers/StreamFormatters
	${SURVEYLIB_ROOT}/source/SpatialObjDLL/headers
	${SURVEYLIB_ROOT}/source/Logs
	${SURVEYLIB_ROOT}/source/Plugins
	${SURVEYLIB_ROOT}/source/Tools/headers
	${SURVEYLIB_ROOT}/source/CSGeoDLL/headers
)

# Directory with test data files; resolved at configure time so tests run from any working directory
target_compile_definitions(UnitTests PRIVATE
	SPATIALOBJECTS_TEST_FILES_DIR="${CMAKE_CURRENT_LIST_DIR}/SpatialObjects/UnitTests/test_files"
)

# GDAL
find_package(GDAL CONFIG REQUIRED)

target_link_libraries (UnitTests PRIVATE
	SpatialObjects
	LSAlgorithms
	SpatialObjDLL
	ProjectFramework
	Plugins
	Logs
	Tools
	CSGeoDLL
	GDAL::GDAL
)

add_test(
	NAME UnitTests
	COMMAND $<TARGET_FILE_NAME:UnitTests>
	WORKING_DIRECTORY $<TARGET_FILE_DIR:UnitTests>
)

# PROJ database (needed by GDAL/OGR for EPSG lookups, e.g. TRegionalGeoid): copy it next to
# the executable and point PROJ at it when running through ctest
find_file(PROJ_DB_FILE proj.db
	HINTS
		"${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share/proj"
		"$ENV{PROJ_DATA}"
	PATH_SUFFIXES share/proj
)
if(PROJ_DB_FILE)
	add_custom_command(TARGET UnitTests POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy_if_different "${PROJ_DB_FILE}" "$<TARGET_FILE_DIR:UnitTests>"
	)
	set_tests_properties(UnitTests PROPERTIES ENVIRONMENT "PROJ_DATA=$<TARGET_FILE_DIR:UnitTests>")
else()
	message(WARNING "proj.db not found: tests relying on EPSG codes (TRegionalGeoid) will fail unless PROJ_DATA is set")
endif()

source_group("SpatialObjects" FILES ${SpatialObjects_SOURCES})
source_group("LSAlgorithms" FILES ${LSAlgorithms_SOURCES})
source_group("SurveyLibDLL" FILES ${SurveyLibDLLTests_SOURCES})
source_group("ProjectFramework" FILES ${ProjectFrameworkTests_SOURCES})
source_group("Plugins" FILES ${PluginsTests_SOURCES})
source_group("Tools" FILES ${ToolsTests_SOURCES})
source_group("CSGeoDLL" FILES ${CSGeoDLLTests_SOURCES})

if(USE_SWISSTOPO)
	copyReframeDLL(UnitTests)
endif()
