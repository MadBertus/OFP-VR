#define APP_VERSION_MAJOR 3
#define APP_VERSION_MINOR 05
#define APP_VERSION_TEXT "3.05"

// Keep the CWR-CE engine/data version for compatibility checks. OFP-VR has a
// separate release sequence so fork releases do not change the base version.
#define OFP_VR_VERSION_MAJOR 0
#define OFP_VR_VERSION_MINOR 100
#define OFP_VR_VERSION_STAGE "Alpha"
#define OFP_VR_VERSION_TEXT "0.100 Alpha"

#define APP_NAME "OFP-VR"
#define APP_NAME_SHORT "OFP-VR"

#define APP_VERSION_NUM	APP_VERSION_MAJOR*100+APP_VERSION_MINOR

#define FILEVER					APP_VERSION_MAJOR,0,0,APP_VERSION_MINOR
#define PRODUCTVER			APP_VERSION_MINOR,0,0,APP_VERSION_MINOR

#define STRFILEVER			APP_VERSION_TEXT "\0"
#define STRPRODUCTVER		APP_VERSION_TEXT "\0" 

#define PRODUCTNAME			APP_NAME "\0"
#define INTERNALNAME		APP_NAME_SHORT "\0"


namespace Poseidon::Foundation
{
} // namespace Poseidon::Foundation
