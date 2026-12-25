// Overlay: android.net.wifi.WifiManager, the generated stub (core/framework/gen-src) with the Wi-Fi on.
//
// Why. The stub answered every question from an empty map: isWifiEnabled() false, getWifiState() 0 (WIFI_STATE_DISABLING),
// getConnectionInfo() and getDhcpInfo() null -- while ConnectivityManager says the phone is on Wi-Fi and connected. An app
// that asks both, as a game's downloader does before it fetches its data, was told there is no Wi-Fi. Asphalt 9's installer
// (GameInstaller.h: getNetworkInfo(TYPE_WIFI).isConnected() && isWifiEnabled()) and its check of a mobile network both said
// no, and it showed that the download had failed.
//
// What differs from the stub: isWifiEnabled() is true and getWifiState() WIFI_STATE_ENABLED, as on a phone on Wi-Fi, which
// is what the rest of the framework says it is; getConnectionInfo() is a network the phone is connected to, as Android 9
// gives it to an app without the location permission ("<unknown ssid>", BSSID 02:00:00:00:00:00), with the phone's IPv4
// address; getDhcpInfo() has that address and its netmask; calculateSignalLevel is Android's formula. The address is the
// IPv4 address of the active Wi-Fi interface (or the legacy interface scan where the shell does not publish network state).
// No association is reported for another transport or an unknown network. WifiLock and MulticastLock count as Android's do.
//
// And the phone's Wi-Fi itself (megler.Wifi, over the shell's Windows.Devices.WiFi): startScan asks for a scan and returns at
// once, SCAN_RESULTS_AVAILABLE_ACTION says when it is done (EXTRA_RESULTS_UPDATED), getScanResults gives its networks as
// ScanResults, registerScanResultsCallback is called after each scan, and getConnectionInfo's network has its name, BSSID,
// signal and channel -- each where the app may have the location, as Android's rules have it, else false, none and the
// connection as before. Google Play services in the app finds the phone's location from these (its network location: Wi-Fi
// networks sent to Google). isScanAlwaysAvailable stays false: Windows scans only with the Wi-Fi on, and has no scanning of
// its own while it is off. isScanThrottleEnabled is false: no app's scans are throttled as Android's are, only none begins
// sooner than three seconds after the last (megler.Wifi.MIN_GAP_MS).
//
// And the connection follows the phone's network (megler.Connectivity): while the phone is on a cellular network, or on none,
// getConnectionInfo is Android's for no Wi-Fi network (DISCONNECTED, no BSSID, no address, network id -1) and getCurrentNetwork
// null, as ConnectivityManager's getNetworkInfo(TYPE_WIFI) says it is not connected.
package android.net.wifi;

@SuppressWarnings({"unchecked", "rawtypes", "deprecation"})
public class WifiManager {
    private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
    public static final java.lang.String ACTION_DISMISS_DIALOG = "android.net.wifi.action.DISMISS_DIALOG";
    public static final java.lang.String ACTION_LAUNCH_DIALOG = "android.net.wifi.action.LAUNCH_DIALOG";
    public static final java.lang.String ACTION_LINK_CONFIGURATION_CHANGED = "android.net.wifi.LINK_CONFIGURATION_CHANGED";
    public static final java.lang.String ACTION_NETWORK_SETTINGS_RESET = "android.net.wifi.action.NETWORK_SETTINGS_RESET";
    public static final java.lang.String ACTION_PASSPOINT_DEAUTH_IMMINENT = "android.net.wifi.action.PASSPOINT_DEAUTH_IMMINENT";
    public static final java.lang.String ACTION_PASSPOINT_ICON = "android.net.wifi.action.PASSPOINT_ICON";
    public static final java.lang.String ACTION_PASSPOINT_LAUNCH_OSU_VIEW = "android.net.wifi.action.PASSPOINT_LAUNCH_OSU_VIEW";
    public static final java.lang.String ACTION_PASSPOINT_OSU_PROVIDERS_LIST = "android.net.wifi.action.PASSPOINT_OSU_PROVIDERS_LIST";
    public static final java.lang.String ACTION_PASSPOINT_SUBSCRIPTION_REMEDIATION = "android.net.wifi.action.PASSPOINT_SUBSCRIPTION_REMEDIATION";
    public static final java.lang.String ACTION_PICK_WIFI_NETWORK = "android.net.wifi.PICK_WIFI_NETWORK";
    public static final java.lang.String ACTION_REFRESH_USER_PROVISIONING = "android.net.wifi.action.REFRESH_USER_PROVISIONING";
    public static final int ACTION_REMOVE_SUGGESTION_DISCONNECT = 2;
    public static final int ACTION_REMOVE_SUGGESTION_LINGER = 1;
    public static final java.lang.String ACTION_REQUEST_DISABLE = "android.net.wifi.action.REQUEST_DISABLE";
    public static final java.lang.String ACTION_REQUEST_ENABLE = "android.net.wifi.action.REQUEST_ENABLE";
    public static final java.lang.String ACTION_REQUEST_SCAN_ALWAYS_AVAILABLE = "android.net.wifi.action.REQUEST_SCAN_ALWAYS_AVAILABLE";
    public static final java.lang.String ACTION_WIFI_NETWORK_SUGGESTION_POST_CONNECTION = "android.net.wifi.action.WIFI_NETWORK_SUGGESTION_POST_CONNECTION";
    public static final java.lang.String ACTION_WIFI_SCAN_AVAILABILITY_CHANGED = "android.net.wifi.action.WIFI_SCAN_AVAILABILITY_CHANGED";
    public static android.net.MacAddress ALL_ZEROS_MAC_ADDRESS;
    public static final int API_ADD_NETWORK = 10;
    public static final int API_ALLOW_AUTOJOIN = 12;
    public static final int API_AUTOJOIN_GLOBAL = 5;
    public static final int API_CONNECT_CONFIG = 13;
    public static final int API_CONNECT_NETWORK_ID = 14;
    public static final int API_DISABLE_NETWORK = 15;
    public static final int API_ENABLE_NETWORK = 16;
    public static final int API_FORGET = 17;
    public static final int API_MAX = 39;
    public static final int API_P2P_CANCEL_CONNECT = 26;
    public static final int API_P2P_CONNECT = 25;
    public static final int API_P2P_CREATE_GROUP = 27;
    public static final int API_P2P_CREATE_GROUP_P2P_CONFIG = 28;
    public static final int API_P2P_DISCOVER_PEERS = 21;
    public static final int API_P2P_DISCOVER_PEERS_ON_SOCIAL_CHANNELS = 22;
    public static final int API_P2P_DISCOVER_PEERS_ON_SPECIFIC_FREQUENCY = 23;
    public static final int API_P2P_DISCOVER_PEERS_WITH_CONFIG_PARAMS = 37;
    public static final int API_P2P_REMOVE_GROUP = 29;
    public static final int API_P2P_SET_CHANNELS = 32;
    public static final int API_P2P_START_LISTENING = 30;
    public static final int API_P2P_STOP_LISTENING = 31;
    public static final int API_P2P_STOP_PEER_DISCOVERY = 24;
    public static final int API_SAVE = 18;
    public static final int API_SCANNING_ENABLED = 1;
    public static final int API_SET_NETWORK_SELECTION_CONFIG = 8;
    public static final int API_SET_ONE_SHOT_SCREEN_ON_CONNECTIVITY_SCAN_DELAY = 7;
    public static final int API_SET_PNO_SCAN_ENABLED = 36;
    public static final int API_SET_PNO_SCAN_SCHEDULE = 38;
    public static final int API_SET_SCAN_SCHEDULE = 6;
    public static final int API_SET_TDLS_ENABLED = 34;
    public static final int API_SET_TDLS_ENABLED_WITH_MAC_ADDRESS = 35;
    public static final int API_SET_THIRD_PARTY_APPS_ENABLING_WIFI_CONFIRMATION_DIALOG = 9;
    public static final int API_SOFT_AP = 3;
    public static final int API_START_LOCAL_ONLY_HOTSPOT = 20;
    public static final int API_START_SCAN = 19;
    public static final int API_TETHERED_HOTSPOT = 4;
    public static final int API_UPDATE_NETWORK = 11;
    public static final int API_WIFI_ENABLED = 2;
    public static final int API_WIFI_SCANNER_START_SCAN = 33;
    public static final java.lang.String BATCHED_SCAN_RESULTS_AVAILABLE_ACTION = "android.net.wifi.BATCHED_RESULTS";
    public static final int CHANGE_REASON_ADDED = 0;
    public static final int CHANGE_REASON_CONFIG_CHANGE = 2;
    public static final int CHANGE_REASON_REMOVED = 1;
    public static final java.lang.String CHANNEL_DATA_KEY_FREQUENCY_MHZ = "CHANNEL_DATA_KEY_FREQUENCY_MHZ";
    public static final java.lang.String CHANNEL_DATA_KEY_NUM_AP = "CHANNEL_DATA_KEY_NUM_AP";
    public static final int COEX_RESTRICTION_SOFTAP = 2;
    public static final int COEX_RESTRICTION_WIFI_AWARE = 4;
    public static final int COEX_RESTRICTION_WIFI_DIRECT = 1;
    public static final java.lang.String CONFIGURED_NETWORKS_CHANGED_ACTION = "android.net.wifi.CONFIGURED_NETWORKS_CHANGE";
    public static final boolean DEFAULT_POOR_NETWORK_AVOIDANCE_ENABLED = false;
    public static final int DEVICE_MOBILITY_STATE_HIGH_MVMT = 1;
    public static final int DEVICE_MOBILITY_STATE_LOW_MVMT = 2;
    public static final int DEVICE_MOBILITY_STATE_STATIONARY = 3;
    public static final int DEVICE_MOBILITY_STATE_UNKNOWN = 0;
    public static final int DIALOG_REPLY_CANCELLED = 3;
    public static final int DIALOG_REPLY_NEGATIVE = 1;
    public static final int DIALOG_REPLY_NEUTRAL = 2;
    public static final int DIALOG_REPLY_POSITIVE = 0;
    public static final int DIALOG_TYPE_P2P_INVITATION_RECEIVED = 3;
    public static final int DIALOG_TYPE_P2P_INVITATION_SENT = 2;
    public static final int DIALOG_TYPE_SIMPLE = 1;
    public static final int DIALOG_TYPE_UNKNOWN = 0;
    public static final int EASY_CONNECT_CRYPTOGRAPHY_CURVE_BRAINPOOLP256R1 = 3;
    public static final int EASY_CONNECT_CRYPTOGRAPHY_CURVE_BRAINPOOLP384R1 = 4;
    public static final int EASY_CONNECT_CRYPTOGRAPHY_CURVE_BRAINPOOLP512R1 = 5;
    public static final int EASY_CONNECT_CRYPTOGRAPHY_CURVE_PRIME256V1 = 0;
    public static final int EASY_CONNECT_CRYPTOGRAPHY_CURVE_SECP384R1 = 1;
    public static final int EASY_CONNECT_CRYPTOGRAPHY_CURVE_SECP521R1 = 2;
    public static final int EASY_CONNECT_NETWORK_ROLE_AP = 1;
    public static final int EASY_CONNECT_NETWORK_ROLE_STA = 0;
    public static final int ERROR_AUTHENTICATING = 1;
    public static final int ERROR_AUTH_FAILURE_EAP_FAILURE = 3;
    public static final int ERROR_AUTH_FAILURE_NONE = 0;
    public static final int ERROR_AUTH_FAILURE_TIMEOUT = 1;
    public static final int ERROR_AUTH_FAILURE_WRONG_PSWD = 2;
    public static final java.lang.String EXTRA_ANQP_ELEMENT_DATA = "android.net.wifi.extra.ANQP_ELEMENT_DATA";
    public static final java.lang.String EXTRA_BSSID = "bssid";
    public static final java.lang.String EXTRA_BSSID_LONG = "android.net.wifi.extra.BSSID_LONG";
    public static final java.lang.String EXTRA_CHANGE_REASON = "changeReason";
    public static final java.lang.String EXTRA_CLOSE_SYSTEM_DIALOGS_EXCEPT_WIFI = "android.net.wifi.extra.CLOSE_SYSTEM_DIALOGS_EXCEPT_WIFI";
    public static final java.lang.String EXTRA_DELAY = "android.net.wifi.extra.DELAY";
    public static final java.lang.String EXTRA_DIALOG_ID = "android.net.wifi.extra.DIALOG_ID";
    public static final java.lang.String EXTRA_DIALOG_LIST_CONTENTS = "android.net.wifi.extra.EXTRA_DIALOG_LIST_CONTENTS";
    public static final java.lang.String EXTRA_DIALOG_LIST_LABELS = "android.net.wifi.extra.EXTRA_DIALOG_LIST_LABELS";
    public static final java.lang.String EXTRA_DIALOG_MESSAGE = "android.net.wifi.extra.DIALOG_MESSAGE";
    public static final java.lang.String EXTRA_DIALOG_MESSAGE_URL = "android.net.wifi.extra.DIALOG_MESSAGE_URL";
    public static final java.lang.String EXTRA_DIALOG_MESSAGE_URL_END = "android.net.wifi.extra.DIALOG_MESSAGE_URL_END";
    public static final java.lang.String EXTRA_DIALOG_MESSAGE_URL_START = "android.net.wifi.extra.DIALOG_MESSAGE_URL_START";
    public static final java.lang.String EXTRA_DIALOG_NEGATIVE_BUTTON_TEXT = "android.net.wifi.extra.DIALOG_NEGATIVE_BUTTON_TEXT";
    public static final java.lang.String EXTRA_DIALOG_NEUTRAL_BUTTON_TEXT = "android.net.wifi.extra.DIALOG_NEUTRAL_BUTTON_TEXT";
    public static final java.lang.String EXTRA_DIALOG_POSITIVE_BUTTON_TEXT = "android.net.wifi.extra.DIALOG_POSITIVE_BUTTON_TEXT";
    public static final java.lang.String EXTRA_DIALOG_TIMEOUT_MS = "android.net.wifi.extra.DIALOG_TIMEOUT_MS";
    public static final java.lang.String EXTRA_DIALOG_TITLE = "android.net.wifi.extra.DIALOG_TITLE";
    public static final java.lang.String EXTRA_DIALOG_TYPE = "android.net.wifi.extra.DIALOG_TYPE";
    public static final java.lang.String EXTRA_ESS = "android.net.wifi.extra.ESS";
    public static final java.lang.String EXTRA_FILENAME = "android.net.wifi.extra.FILENAME";
    public static final java.lang.String EXTRA_ICON = "android.net.wifi.extra.ICON";
    public static final java.lang.String EXTRA_LINK_PROPERTIES = "android.net.wifi.extra.LINK_PROPERTIES";
    public static final java.lang.String EXTRA_MULTIPLE_NETWORKS_CHANGED = "multipleChanges";
    public static final java.lang.String EXTRA_NETWORK_CAPABILITIES = "networkCapabilities";
    public static final java.lang.String EXTRA_NETWORK_INFO = "networkInfo";
    public static final java.lang.String EXTRA_NETWORK_SUGGESTION = "android.net.wifi.extra.NETWORK_SUGGESTION";
    public static final java.lang.String EXTRA_NEW_RSSI = "newRssi";
    public static final java.lang.String EXTRA_NEW_STATE = "newState";
    public static final java.lang.String EXTRA_OSU_NETWORK = "android.net.wifi.extra.OSU_NETWORK";
    public static final java.lang.String EXTRA_P2P_DEVICE_NAME = "android.net.wifi.extra.P2P_DEVICE_NAME";
    public static final java.lang.String EXTRA_P2P_DISPLAY_PASSWORD = "android.net.wifi.extra.P2P_DISPLAY_PASSWORD";
    public static final java.lang.String EXTRA_P2P_DISPLAY_PIN = "android.net.wifi.extra.P2P_DISPLAY_PIN";
    public static final java.lang.String EXTRA_P2P_PASSWORD_REQUESTED = "android.net.wifi.extra.P2P_PASSWORD_REQUESTED";
    public static final java.lang.String EXTRA_P2P_PIN_REQUESTED = "android.net.wifi.extra.P2P_PIN_REQUESTED";
    public static final java.lang.String EXTRA_PARAM_KEY_ATTRIBUTION_SOURCE = "EXTRA_PARAM_KEY_ATTRIBUTION_SOURCE";
    public static final java.lang.String EXTRA_PREVIOUS_WIFI_AP_STATE = "previous_wifi_state";
    public static final java.lang.String EXTRA_PREVIOUS_WIFI_STATE = "previous_wifi_state";
    public static final java.lang.String EXTRA_RESULTS_UPDATED = "resultsUpdated";
    public static final java.lang.String EXTRA_SCAN_AVAILABLE = "android.net.wifi.extra.SCAN_AVAILABLE";
    public static final java.lang.String EXTRA_SUBSCRIPTION_REMEDIATION_METHOD = "android.net.wifi.extra.SUBSCRIPTION_REMEDIATION_METHOD";
    public static final java.lang.String EXTRA_SUPPLICANT_CONNECTED = "connected";
    public static final java.lang.String EXTRA_SUPPLICANT_ERROR = "supplicantError";
    public static final java.lang.String EXTRA_SUPPLICANT_ERROR_REASON = "supplicantErrorReason";
    public static final java.lang.String EXTRA_URL = "android.net.wifi.extra.URL";
    public static final java.lang.String EXTRA_WIFI_AP_FAILURE_REASON = "android.net.wifi.extra.WIFI_AP_FAILURE_REASON";
    public static final java.lang.String EXTRA_WIFI_AP_INTERFACE_NAME = "android.net.wifi.extra.WIFI_AP_INTERFACE_NAME";
    public static final java.lang.String EXTRA_WIFI_AP_MODE = "android.net.wifi.extra.WIFI_AP_MODE";
    public static final java.lang.String EXTRA_WIFI_AP_STATE = "wifi_state";
    public static final java.lang.String EXTRA_WIFI_CONFIGURATION = "wifiConfiguration";
    public static final java.lang.String EXTRA_WIFI_CREDENTIAL_EVENT_TYPE = "et";
    public static final java.lang.String EXTRA_WIFI_CREDENTIAL_SSID = "ssid";
    public static final java.lang.String EXTRA_WIFI_INFO = "wifiInfo";
    public static final java.lang.String EXTRA_WIFI_STATE = "wifi_state";
    public static final int FLAG_SEND_DHCP_HOSTNAME_RESTRICTION_OPEN = 1;
    public static final int FLAG_SEND_DHCP_HOSTNAME_RESTRICTION_SECURE = 2;
    public static final int IFACE_IP_MODE_CONFIGURATION_ERROR = 0;
    public static final int IFACE_IP_MODE_LOCAL_ONLY = 2;
    public static final int IFACE_IP_MODE_TETHERED = 1;
    public static final int IFACE_IP_MODE_UNSPECIFIED = -1;
    public static final int INVALID_DIALOG_ID = -1;
    public static final java.lang.String LINK_CONFIGURATION_CHANGED_ACTION = "android.net.wifi.LINK_CONFIGURATION_CHANGED";
    public static final int MLO_MODE_DEFAULT = 0;
    public static final int MLO_MODE_HIGH_THROUGHPUT = 2;
    public static final int MLO_MODE_LOW_LATENCY = 1;
    public static final int MLO_MODE_LOW_POWER = 3;
    public static final java.lang.String NETWORK_IDS_CHANGED_ACTION = "android.net.wifi.NETWORK_IDS_CHANGED";
    public static final java.lang.String NETWORK_STATE_CHANGED_ACTION = "android.net.wifi.STATE_CHANGE";
    public static final int NETWORK_SUGGESTIONS_MAX_PER_APP_HIGH_RAM = 1024;
    public static final int NETWORK_SUGGESTIONS_MAX_PER_APP_LOW_RAM = 256;
    public static final long NOT_OVERRIDE_EXISTING_NETWORKS_ON_RESTORE = 234793325L;
    public static final int PASSPOINT_HOME_NETWORK = 0;
    public static final int PASSPOINT_ROAMING_NETWORK = 1;
    public static final int PNO_SCAN_STATE_DISABLED_UNTIL_REBOOT = 0;
    public static final int PNO_SCAN_STATE_DISABLED_UNTIL_WIFI_TOGGLE = 1;
    public static final int PNO_SCAN_STATE_ENABLED = 2;
    public static final int QOS_REQUEST_STATUS_ALREADY_ACTIVE = 1;
    public static final int QOS_REQUEST_STATUS_FAILURE_UNKNOWN = 4;
    public static final int QOS_REQUEST_STATUS_INSUFFICIENT_RESOURCES = 2;
    public static final int QOS_REQUEST_STATUS_INVALID_PARAMETERS = 3;
    public static final int QOS_REQUEST_STATUS_TRACKING = 0;
    public static final int ROAMING_MODE_AGGRESSIVE = 2;
    public static final int ROAMING_MODE_NONE = 0;
    public static final int ROAMING_MODE_NORMAL = 1;
    public static final java.lang.String RSSI_CHANGED_ACTION = "android.net.wifi.RSSI_CHANGED";
    public static final int RSSI_LEVELS = 5;
    public static final int SAP_CLIENT_BLOCK_REASON_CODE_BLOCKED_BY_USER = 0;
    public static final int SAP_CLIENT_BLOCK_REASON_CODE_NO_MORE_STAS = 1;
    public static final int SAP_CLIENT_DISCONNECT_REASON_CODE_UNSPECIFIED = 2;
    public static final int SAP_START_FAILURE_GENERAL = 0;
    public static final int SAP_START_FAILURE_NO_CHANNEL = 1;
    public static final int SAP_START_FAILURE_UNSUPPORTED_CONFIGURATION = 2;
    public static final int SAP_START_FAILURE_USER_REJECTED = 3;
    public static final java.lang.String SCAN_RESULTS_AVAILABLE_ACTION = "android.net.wifi.SCAN_RESULTS";
    public static final int STATUS_LOCAL_ONLY_CONNECTION_FAILURE_ASSOCIATION = 1;
    public static final int STATUS_LOCAL_ONLY_CONNECTION_FAILURE_AUTHENTICATION = 2;
    public static final int STATUS_LOCAL_ONLY_CONNECTION_FAILURE_IP_PROVISIONING = 3;
    public static final int STATUS_LOCAL_ONLY_CONNECTION_FAILURE_NOT_FOUND = 4;
    public static final int STATUS_LOCAL_ONLY_CONNECTION_FAILURE_NO_RESPONSE = 5;
    public static final int STATUS_LOCAL_ONLY_CONNECTION_FAILURE_UNKNOWN = 0;
    public static final int STATUS_LOCAL_ONLY_CONNECTION_FAILURE_USER_REJECT = 6;
    public static final int STATUS_NETWORK_SUGGESTIONS_ERROR_ADD_DUPLICATE = 3;
    public static final int STATUS_NETWORK_SUGGESTIONS_ERROR_ADD_EXCEEDS_MAX_PER_APP = 4;
    public static final int STATUS_NETWORK_SUGGESTIONS_ERROR_ADD_INVALID = 7;
    public static final int STATUS_NETWORK_SUGGESTIONS_ERROR_ADD_NOT_ALLOWED = 6;
    public static final int STATUS_NETWORK_SUGGESTIONS_ERROR_APP_DISALLOWED = 2;
    public static final int STATUS_NETWORK_SUGGESTIONS_ERROR_INTERNAL = 1;
    public static final int STATUS_NETWORK_SUGGESTIONS_ERROR_REMOVE_INVALID = 5;
    public static final int STATUS_NETWORK_SUGGESTIONS_ERROR_RESTRICTED_BY_ADMIN = 8;
    public static final int STATUS_NETWORK_SUGGESTIONS_SUCCESS = 0;
    public static final int STATUS_SUGGESTION_APPROVAL_APPROVED_BY_CARRIER_PRIVILEGE = 4;
    public static final int STATUS_SUGGESTION_APPROVAL_APPROVED_BY_USER = 2;
    public static final int STATUS_SUGGESTION_APPROVAL_PENDING = 1;
    public static final int STATUS_SUGGESTION_APPROVAL_REJECTED_BY_USER = 3;
    public static final int STATUS_SUGGESTION_APPROVAL_UNKNOWN = 0;
    public static final int STATUS_SUGGESTION_CONNECTION_FAILURE_ASSOCIATION = 1;
    public static final int STATUS_SUGGESTION_CONNECTION_FAILURE_AUTHENTICATION = 2;
    public static final int STATUS_SUGGESTION_CONNECTION_FAILURE_IP_PROVISIONING = 3;
    public static final int STATUS_SUGGESTION_CONNECTION_FAILURE_UNKNOWN = 0;
    public static final java.lang.String SUPPLICANT_CONNECTION_CHANGE_ACTION = "android.net.wifi.supplicant.CONNECTION_CHANGE";
    public static final java.lang.String SUPPLICANT_STATE_CHANGED_ACTION = "android.net.wifi.supplicant.STATE_CHANGE";
    public static final java.lang.String TWT_CAPABILITIES_KEY_BOOLEAN_TWT_REQUESTER = "key_requester";
    public static final java.lang.String TWT_CAPABILITIES_KEY_INT_MAX_WAKE_DURATION_MICROS = "key_max_wake_duration";
    public static final java.lang.String TWT_CAPABILITIES_KEY_INT_MIN_WAKE_DURATION_MICROS = "key_min_wake_duration";
    public static final java.lang.String TWT_CAPABILITIES_KEY_LONG_MAX_WAKE_INTERVAL_MICROS = "key_max_wake_interval";
    public static final java.lang.String TWT_CAPABILITIES_KEY_LONG_MIN_WAKE_INTERVAL_MICROS = "key_min_wake_interval";
    public static final java.lang.String UNKNOWN_SSID = "<unknown ssid>";
    public static final int VERBOSE_LOGGING_LEVEL_DISABLED = 0;
    public static final int VERBOSE_LOGGING_LEVEL_ENABLED = 1;
    public static final int VERBOSE_LOGGING_LEVEL_ENABLED_SHOW_KEY = 2;
    public static final int VERBOSE_LOGGING_LEVEL_WIFI_AWARE_ENABLED_ONLY = 3;
    public static final java.lang.String WIFI_AP_STATE_CHANGED_ACTION = "android.net.wifi.WIFI_AP_STATE_CHANGED";
    public static final int WIFI_AP_STATE_DISABLED = 11;
    public static final int WIFI_AP_STATE_DISABLING = 10;
    public static final int WIFI_AP_STATE_ENABLED = 13;
    public static final int WIFI_AP_STATE_ENABLING = 12;
    public static final int WIFI_AP_STATE_FAILED = 14;
    public static final java.lang.String WIFI_CREDENTIAL_CHANGED_ACTION = "android.net.wifi.WIFI_CREDENTIAL_CHANGED";
    public static final int WIFI_CREDENTIAL_FORGOT = 1;
    public static final int WIFI_CREDENTIAL_SAVED = 0;
    public static final int WIFI_FEATURE_ADDITIONAL_STA_LOCAL_ONLY = 44;
    public static final int WIFI_FEATURE_ADDITIONAL_STA_MBB = 45;
    public static final int WIFI_FEATURE_ADDITIONAL_STA_MULTI_INTERNET = 53;
    public static final int WIFI_FEATURE_ADDITIONAL_STA_RESTRICTED = 46;
    public static final int WIFI_FEATURE_AGGRESSIVE_ROAMING_MODE_SUPPORT = 61;
    public static final int WIFI_FEATURE_AP_RAND_MAC = 34;
    public static final int WIFI_FEATURE_AP_STA = 15;
    public static final int WIFI_FEATURE_AWARE = 6;
    public static final int WIFI_FEATURE_BRIDGED_AP = 42;
    public static final int WIFI_FEATURE_CONFIG_NDO = 21;
    public static final int WIFI_FEATURE_CONNECTED_RAND_MAC = 33;
    public static final int WIFI_FEATURE_CONTROL_ROAMING = 23;
    public static final int WIFI_FEATURE_D2AP_RTT = 8;
    public static final int WIFI_FEATURE_D2D_RTT = 7;
    public static final int WIFI_FEATURE_D2D_WHEN_INFRA_STA_DISABLED = 62;
    public static final int WIFI_FEATURE_DECORATED_IDENTITY = 51;
    public static final int WIFI_FEATURE_DPP = 31;
    public static final int WIFI_FEATURE_DPP_AKM = 54;
    public static final int WIFI_FEATURE_DPP_ENROLLEE_RESPONDER = 47;
    public static final int WIFI_FEATURE_DUAL_BAND_SIMULTANEOUS = 57;
    public static final int WIFI_FEATURE_FILS_SHA256 = 38;
    public static final int WIFI_FEATURE_FILS_SHA384 = 39;
    public static final int WIFI_FEATURE_IE_WHITELIST = 24;
    public static final int WIFI_FEATURE_INFRA = 0;
    public static final int WIFI_FEATURE_INFRA_60G = 43;
    public static final int WIFI_FEATURE_LINK_LAYER_STATS = 16;
    public static final int WIFI_FEATURE_LOGGER = 17;
    public static final int WIFI_FEATURE_LOW_LATENCY = 30;
    public static final int WIFI_FEATURE_MBO = 35;
    public static final int WIFI_FEATURE_MKEEP_ALIVE = 20;
    public static final int WIFI_FEATURE_MOBILE_HOTSPOT = 4;
    public static final int WIFI_FEATURE_MULTIPLE_MLD_ON_SAP = 64;
    public static final int WIFI_FEATURE_OCE = 36;
    public static final int WIFI_FEATURE_OWE = 29;
    public static final int WIFI_FEATURE_P2P = 3;
    public static final int WIFI_FEATURE_P2P_RAND_MAC = 32;
    public static final int WIFI_FEATURE_PASSPOINT = 2;
    public static final int WIFI_FEATURE_PASSPOINT_TERMS_AND_CONDITIONS = 48;
    public static final int WIFI_FEATURE_PNO = 10;
    public static final int WIFI_FEATURE_RSSI_MONITOR = 19;
    public static final int WIFI_FEATURE_SAE_H2E = 49;
    public static final int WIFI_FEATURE_SAE_PK = 40;
    public static final int WIFI_FEATURE_SCANNER = 5;
    public static final int WIFI_FEATURE_SCAN_RAND = 25;
    public static final int WIFI_FEATURE_SET_TLS_MINIMUM_VERSION = 55;
    public static final int WIFI_FEATURE_SOFTAP_MLO = 63;
    public static final int WIFI_FEATURE_STA_BRIDGED_AP = 41;
    public static final int WIFI_FEATURE_T2LM_NEGOTIATION = 58;
    public static final int WIFI_FEATURE_TDLS = 12;
    public static final int WIFI_FEATURE_TDLS_OFFCHANNEL = 13;
    public static final int WIFI_FEATURE_TLS_V1_3 = 56;
    public static final int WIFI_FEATURE_TRUST_ON_FIRST_USE = 52;
    public static final int WIFI_FEATURE_TX_POWER_LIMIT = 26;
    public static final int WIFI_FEATURE_WAPI = 37;
    public static final int WIFI_FEATURE_WEP = 59;
    public static final int WIFI_FEATURE_WFD_R2 = 50;
    public static final int WIFI_FEATURE_WPA3_SAE = 27;
    public static final int WIFI_FEATURE_WPA3_SUITE_B = 28;
    public static final int WIFI_FEATURE_WPA_PERSONAL = 60;
    public static final int WIFI_FREQUENCY_BAND_2GHZ = 2;
    public static final int WIFI_FREQUENCY_BAND_5GHZ = 1;
    public static final int WIFI_FREQUENCY_BAND_AUTO = 0;
    public static final int WIFI_INTERFACE_TYPE_AP = 1;
    public static final int WIFI_INTERFACE_TYPE_AWARE = 2;
    public static final int WIFI_INTERFACE_TYPE_DIRECT = 3;
    public static final int WIFI_INTERFACE_TYPE_STA = 0;
    public static final int WIFI_MODE_FULL = 1;
    public static final int WIFI_MODE_FULL_HIGH_PERF = 3;
    public static final int WIFI_MODE_FULL_LOW_LATENCY = 4;
    public static final int WIFI_MODE_NO_LOCKS_HELD = 0;
    public static final int WIFI_MODE_SCAN_ONLY = 2;
    public static final int WIFI_MULTI_INTERNET_MODE_DBS_AP = 1;
    public static final int WIFI_MULTI_INTERNET_MODE_DISABLED = 0;
    public static final int WIFI_MULTI_INTERNET_MODE_MULTI_AP = 2;
    public static final java.lang.String WIFI_STATE_CHANGED_ACTION = "android.net.wifi.WIFI_STATE_CHANGED";
    public static final int WIFI_STATE_DISABLED = 1;
    public static final int WIFI_STATE_DISABLING = 0;
    public static final int WIFI_STATE_ENABLED = 3;
    public static final int WIFI_STATE_ENABLING = 2;
    public static final int WIFI_STATE_UNKNOWN = 4;
    public static final int WPS_AUTH_FAILURE = 6;
    public static final int WPS_OVERLAP_ERROR = 3;
    public static final int WPS_TIMED_OUT = 7;
    public static final int WPS_TKIP_ONLY_PROHIBITED = 5;
    public static final int WPS_WEP_PROHIBITED = 4;
    public WifiManager(android.content.Context p0, android.net.wifi.IWifiManager p1) {}
    /* Android's: -100 dBm and below is the lowest level, -55 and above the highest, evenly between. */
    public static int calculateSignalLevel(int rssi, int numLevels) {
        if (rssi <= -100) return 0;
        if (rssi >= -55) return numLevels - 1;
        return (int) ((float) (rssi + 100) * (numLevels - 1) / 45f);
    }
    public static int compareSignalLevel(int rssiA, int rssiB) { return rssiA - rssiB; }
    public static int getEasyConnectMaxAllowedResponderDeviceInfoLength() { return 0; }
    public static int getMaxNumberOfNetworkSuggestionsPerApp(boolean p0) { return 0; }
    public static int getMaxNumberOfPoliciesPerQosRequest() { return 0; }
    public static android.util.SparseArray parseDppChannelList(java.lang.String p0) { return null; }
    public void addCustomDhcpOptions(android.net.wifi.WifiSsid p0, byte[] p1, java.util.List p2) {}
    public void addLocalOnlyConnectionFailureListener(java.util.concurrent.Executor p0, android.net.wifi.WifiManager.LocalOnlyConnectionFailureListener p1) {}
    public int addNetwork(android.net.wifi.WifiConfiguration p0) { return 0; }
    public android.net.wifi.WifiManager.AddNetworkResult addNetworkPrivileged(android.net.wifi.WifiConfiguration p0) { return null; }
    public int addNetworkSuggestions(java.util.List p0) { return 0; }
    public void addOnWifiUsabilityStatsListener(java.util.concurrent.Executor p0, android.net.wifi.WifiManager.OnWifiUsabilityStatsListener p1) {}
    public void addOrUpdatePasspointConfiguration(android.net.wifi.hotspot2.PasspointConfiguration p0) {}
    public void addQosPolicies(java.util.List p0, java.util.concurrent.Executor p1, java.util.function.Consumer p2) {}
    public void addRestrictAutoJoinToSubIdCallback(java.util.concurrent.Executor p0, android.net.wifi.WifiManager.RestrictAutoJoinToSubIdCallback p1) {}
    public void addSuggestionConnectionStatusListener(java.util.concurrent.Executor p0, android.net.wifi.WifiManager.SuggestionConnectionStatusListener p1) {}
    public void addSuggestionUserApprovalStatusListener(java.util.concurrent.Executor p0, android.net.wifi.WifiManager.SuggestionUserApprovalStatusListener p1) {}
    public void addWifiLowLatencyLockListener(java.util.concurrent.Executor p0, android.net.wifi.WifiManager.WifiLowLatencyLockListener p1) {}
    public void addWifiNetworkStateChangedListener(java.util.concurrent.Executor p0, android.net.wifi.WifiManager.WifiNetworkStateChangedListener p1) {}
    public void addWifiStateChangedListener(java.util.concurrent.Executor p0, android.net.wifi.WifiManager.WifiStateChangedListener p1) {}
    public void addWifiVerboseLoggingStatusChangedListener(java.util.concurrent.Executor p0, android.net.wifi.WifiManager.WifiVerboseLoggingStatusChangedListener p1) {}
    public void allowAutojoin(int p0, boolean p1) {}
    public void allowAutojoinGlobal(boolean p0) {}
    public void allowAutojoinPasspoint(java.lang.String p0, boolean p1) {}
    public int calculateSignalLevel(int rssi) { return calculateSignalLevel(rssi, 5); }
    public void cancelLocalOnlyHotspotRequest() {}
    public void cancelWps(android.net.wifi.WifiManager.WpsCallback p0) {}
    public void clearExternalPnoScanRequest() {}
    public void clearOverrideCountryCode() {}
    public void clearWifiConnectedNetworkScorer() {}
    public void connect(int p0, android.net.wifi.WifiManager.ActionListener p1) {}
    /*
     * The phone joined to a network, as Android's connect does it for Android's own Settings (a network tapped, its password
     * given): the configuration's SSID (quoted as Android writes it, or in hex) and its password (preSharedKey, or the first
     * WEP key; quoted, or none), asked of Windows' adapter on a thread of its own (megler.WifiNative.join, which waits for
     * Windows); the listener hears onSuccess once Windows joined it, else onFailure(ERROR), on the main thread, and
     * NETWORK_STATE_CHANGED_ACTION follows with the network as it is then. A network by its id alone (connect(int)) is one
     * of getConfiguredNetworks, which Windows keeps to itself: none here.
     */
    public void connect(final android.net.wifi.WifiConfiguration p0, final android.net.wifi.WifiManager.ActionListener p1) {
        if (p0 == null) throw new IllegalArgumentException("config cannot be null");
        final byte[] ssid = meglerSsid(p0.SSID);
        final String key = p0.preSharedKey != null ? p0.preSharedKey : p0.wepKeys != null && p0.wepKeys.length > 0 ? p0.wepKeys[0] : null;
        final String password = key == null || key.equals("*") ? null : key.length() > 1 && key.startsWith("\"") && key.endsWith("\"") ? key.substring(1, key.length() - 1) : key;
        final android.os.Handler main = new android.os.Handler(android.os.Looper.getMainLooper());
        new Thread(() -> {
            int r = ssid != null ? megler.WifiNative.join(ssid, password) : megler.WifiNative.JOIN_FAILED;
            megler.Wifi.forget();
            main.post(() -> {
                if (p1 != null) {
                    if (r == megler.WifiNative.JOIN_OK) p1.onSuccess();
                    else p1.onFailure(0);
                }
                megler.Broadcasts.send(megler.AppRunner.application(), megler.Broadcasts.wifiNetwork());
            });
        }, "WifiJoin").start();
    }
    /* A configuration's SSID as bytes: "quoted" UTF-8, or hex digits as Android writes a name that is not text; null for none. */
    private static byte[] meglerSsid(java.lang.String s) {
        if (s == null || s.isEmpty()) return null;
        if (s.length() > 1 && s.startsWith("\"") && s.endsWith("\"")) return s.substring(1, s.length() - 1).getBytes(java.nio.charset.StandardCharsets.UTF_8);
        if (s.length() % 2 != 0) return s.getBytes(java.nio.charset.StandardCharsets.UTF_8);
        byte[] out = new byte[s.length() / 2];
        for (int i = 0; i < out.length; i++) {
            int hi = Character.digit(s.charAt(2 * i), 16), lo = Character.digit(s.charAt(2 * i + 1), 16);
            if (hi < 0 || lo < 0) return s.getBytes(java.nio.charset.StandardCharsets.UTF_8);
            out[i] = (byte) (hi << 4 | lo);
        }
        return out;
    }
    public android.net.wifi.WifiManager.MulticastLock createMulticastLock(java.lang.String p0) { return new MulticastLock(); }
    public android.net.wifi.WifiManager.WifiLock createWifiLock(int p0, java.lang.String p1) { return new WifiLock(); }
    public android.net.wifi.WifiManager.WifiLock createWifiLock(java.lang.String p0) { return new WifiLock(); }
    public void disable(int p0, android.net.wifi.WifiManager.ActionListener p1) {}
    public void disableEphemeralNetwork(java.lang.String p0) {}
    public void disableMscs() {}
    public boolean disableNetwork(int p0) { return false; }
    public void disallowCurrentSuggestedNetwork(android.net.wifi.BlockingOption p0) {}
    public boolean disconnect() { return false; }
    public void enableMscs(android.net.wifi.MscsParams p0) {}
    public boolean enableNetwork(int p0, boolean p1) { return false; }
    public void enableVerboseLogging(int p0) {}
    public void factoryReset() {}
    public void flushPasspointAnqpCache() {}
    /* Windows keeps the networks it knows: an app may list them (getConfiguredNetworks) and not forget one. The listener hears
       onFailure(ERROR), and the user is told why, as Android's Settings shows nothing of its own for a refusal. */
    public void forget(int p0, final android.net.wifi.WifiManager.ActionListener p1) {
        android.util.Log.w("Megler", "wifi: forget network " + p0 + ": Windows keeps the networks it knows, and an app may not forget one");
        final android.content.Context c = megler.ContextImpl.app();
        new android.os.Handler(android.os.Looper.getMainLooper()).post(() -> {
            android.widget.Toast.makeText(c, "Windows keeps the Wi-Fi networks it knows; an app can't forget one.", android.widget.Toast.LENGTH_LONG).show();
            if (p1 != null) p1.onFailure(0);
        });
    }
    public java.util.List getAllMatchingWifiConfigs(java.util.List p0) { return new java.util.ArrayList(); }
    public java.util.List getAllowedChannels(int p0, int p1) { return new java.util.ArrayList(); }
    public void getAutojoinDisallowedSecurityTypes(java.util.concurrent.Executor p0, java.util.function.Consumer p1) {}
    public java.util.List getAvailableAdvancedProtectionFeatures() { return (meglerProps.get("AvailableAdvancedProtectionFeatures") != null ? (java.util.List) meglerProps.get("AvailableAdvancedProtectionFeatures") : new java.util.ArrayList()); }
    public void getBssidBlocklist(java.util.List p0, java.util.concurrent.Executor p1, java.util.function.Consumer p2) {}
    public java.util.List getCallerConfiguredNetworks() { return (meglerProps.get("CallerConfiguredNetworks") != null ? (java.util.List) meglerProps.get("CallerConfiguredNetworks") : new java.util.ArrayList()); }
    public void getChannelData(java.util.concurrent.Executor p0, java.util.function.Consumer p1) {}
    /*
     * The networks Windows knows, its saved Wi-Fi profiles (megler.WifiNative.known), as Android's saved networks: one
     * configuration for each, its SSID quoted, its security by the profile's authentication, an id of its own (its place,
     * from 1), CURRENT for the one the phone is on. For an app that may have them as Android lets it -- Android's own
     * Settings (NETWORK_SETTINGS), an app with the location (megler.Wifi.refusal) --; none for any other. Windows lets no
     * app forget one (forget). They were none at all.
     */
    public java.util.List getConfiguredNetworks() {
        java.util.ArrayList<android.net.wifi.WifiConfiguration> out = new java.util.ArrayList<>();
        if (megler.Wifi.refusal() != null) return out;
        String[] known = megler.WifiNative.known();
        if (known == null) return out;
        android.net.wifi.WifiInfo now = getConnectionInfo();
        String current = now != null ? now.getSSID() : null;
        for (int i = 0; i < known.length; i++) {
            int tab = known[i].indexOf('\t');
            if (tab <= 0) continue;
            String kind = known[i].substring(0, tab), name = known[i].substring(tab + 1);
            android.net.wifi.WifiConfiguration w = new android.net.wifi.WifiConfiguration();
            w.SSID = "\"" + name + "\"";
            w.networkId = i + 1;
            if ("open".equals(kind)) w.allowedKeyManagement.set(android.net.wifi.WifiConfiguration.KeyMgmt.NONE);
            else if ("wep".equals(kind)) { w.allowedKeyManagement.set(android.net.wifi.WifiConfiguration.KeyMgmt.NONE); w.allowedAuthAlgorithms.set(android.net.wifi.WifiConfiguration.AuthAlgorithm.SHARED); }
            else if ("eap".equals(kind)) w.allowedKeyManagement.set(android.net.wifi.WifiConfiguration.KeyMgmt.WPA_EAP);
            else w.allowedKeyManagement.set(android.net.wifi.WifiConfiguration.KeyMgmt.WPA_PSK);
            w.status = w.SSID.equals(current) ? 0 /* CURRENT */ : 2 /* ENABLED */;
            /* (Windows keeps a profile of a network it joined: one Android's Settings connects to again with a tap, as to a saved
               network that has connected, instead of asking for its password -- WifiSettings asks getHasEverConnected) */
            w.getNetworkSelectionStatus().setHasEverConnected(true);
            out.add(w);
        }
        return out;
    }
    /*
     * The network the phone is on; its network id that of its saved configuration as getConfiguredNetworks numbers them (-1 for
     * one Windows keeps no profile of), as Android's is the current configuration's. It was 0, which no configuration has, and
     * Android's Settings, which matches the connection to its saved network by that id (settingslib's
     * AccessPoint.isInfoForThisAccessPoint), showed the network it is on as "Saved", not connected, once its list was updated.
     */
    public android.net.wifi.WifiInfo getConnectionInfo() {
        long snapshot = megler.NetworkNative.snapshot();
        android.net.Network network = currentWifi(snapshot);
        android.net.wifi.WifiInfo w = isLegacyNetwork(snapshot)
                ? megler.Wifi.connection(meglerAddress()[0])
                : network == null ? WifiInfo.meglerDisconnected() : megler.Wifi.associated(addressOn(network)[0]);
        if (w == null || megler.Wifi.refusal() != null) return w;
        String ssid = w.getSSID();
        int id = -1;
        String[] known = ssid != null && ssid.length() > 1 && ssid.startsWith("\"") ? megler.WifiNative.known() : null;
        for (int i = 0; known != null && i < known.length; i++) {
            int tab = known[i].indexOf('\t');
            if (tab > 0 && ssid.equals("\"" + known[i].substring(tab + 1) + "\"")) { id = i + 1; break; }
        }
        if (w.getNetworkId() != id) w.setNetworkId(id);
        return w;
    }
    public java.lang.String getCountryCode() { return (java.lang.String) meglerProps.get("CountryCode"); }
    public android.net.Network getCurrentNetwork() { return currentWifi(megler.NetworkNative.snapshot()); }
    public java.lang.String getCurrentNetworkWpsNfcConfigurationToken() { return (java.lang.String) meglerProps.get("CurrentNetworkWpsNfcConfigurationToken"); }
    public android.net.DhcpInfo getDhcpInfo() {
        long snapshot = megler.NetworkNative.snapshot();
        boolean legacy = isLegacyNetwork(snapshot);
        int[] a = legacy ? meglerAddress() : addressOn(currentWifi(snapshot));
        android.net.DhcpInfo d = new android.net.DhcpInfo();
        d.ipAddress = a[0];
        d.netmask = a[1];
        d.leaseDuration = legacy ? 3600 : 0;
        return d;
    }

    private static final android.net.ConnectivityManager CONNECTIVITY = new android.net.ConnectivityManager();
    private static final java.util.concurrent.atomic.AtomicBoolean REPORTED_LINK = new java.util.concurrent.atomic.AtomicBoolean();
    private static boolean isLegacyNetwork(long snapshot) { return (snapshot & 3) == 3; }
    private static android.net.Network currentWifi(long snapshot) {
        int state = (int) snapshot, id = (int) (snapshot >>> 32);
        if (id == 0 || ((state & 3) != 2 && !isLegacyNetwork(snapshot))) return null;
        android.net.Network network = new android.net.Network(id);
        android.net.NetworkCapabilities caps = CONNECTIVITY.getNetworkCapabilities(network);
        return caps != null && caps.hasTransport(android.net.NetworkCapabilities.TRANSPORT_WIFI) ? network : null;
    }
    private static int[] addressOn(android.net.Network network) {
        if (network != null) {
            android.net.LinkProperties link = CONNECTIVITY.getLinkProperties(network);
            if (link != null) {
                for (android.net.LinkAddress address : link.getLinkAddresses()) {
                    if (!(address.getAddress() instanceof java.net.Inet4Address)) continue;
                    if (REPORTED_LINK.compareAndSet(false, true))
                        android.util.Log.i("MeglerWifi", "ACL network: WifiManager using the active Wi-Fi link address");
                    return packedAddress(address.getAddress(), address.getPrefixLength());
                }
            }
        }
        return new int[] {0, 0};
    }
    private static int[] packedAddress(java.net.InetAddress address, int prefix) {
        byte[] b = address.getAddress();
        int mask = prefix <= 0 ? 0 : prefix >= 32 ? -1 : -1 << (32 - prefix);
        int ip = (b[0] & 0xff) | (b[1] & 0xff) << 8 | (b[2] & 0xff) << 16 | (b[3] & 0xff) << 24;
        return new int[] {ip, Integer.reverseBytes(mask)};
    }

    /*
     * The phone's IPv4 address and its netmask, as Android puts them in an int (the first byte lowest); zeros when it has none.
     * As it was at most a second ago: each answer listed every interface and its addresses (NetworkInterface), and Yandex
     * Maps asked for its connection's over and over (package 537). Callers only read the array.
     */
    private static int[] sAddress;
    private static long sAddressAt;
    private static int[] meglerAddress() {
        long now = android.os.SystemClock.uptimeMillis();
        synchronized (WifiManager.class) {
            if (sAddress != null && now - sAddressAt < 1000) return sAddress;
        }
        int[] a = meglerAddressNow();
        synchronized (WifiManager.class) {
            sAddress = a;
            sAddressAt = now;
        }
        return a;
    }
    private static int[] meglerAddressNow() {
        try {
            for (java.util.Enumeration<java.net.NetworkInterface> e = java.net.NetworkInterface.getNetworkInterfaces(); e != null && e.hasMoreElements();) {
                java.net.NetworkInterface n = e.nextElement();
                if (!n.isUp() || n.isLoopback()) continue;
                for (java.net.InterfaceAddress ia : n.getInterfaceAddresses()) {
                    if (!(ia.getAddress() instanceof java.net.Inet4Address)) continue;
                    return packedAddress(ia.getAddress(), ia.getNetworkPrefixLength());
                }
            }
        } catch (Exception ex) {
            /* no list of interfaces: no address */
        }
        return new int[] { 0, 0 };
    }
    public boolean getEnableAutoJoinWhenAssociated() { return (meglerProps.get("EnableAutoJoinWhenAssociated") instanceof Boolean ? (Boolean) meglerProps.get("EnableAutoJoinWhenAssociated") : false); }
    public java.lang.String[] getFactoryMacAddresses() { return (java.lang.String[]) meglerProps.get("FactoryMacAddresses"); }
    public void getLastCallerInfoForApi(int p0, java.util.concurrent.Executor p1, java.util.function.BiConsumer p2) {}
    public void getLinkLayerStatsPollingInterval(java.util.concurrent.Executor p0, java.util.function.Consumer p1) {}
    public java.util.Map getMatchingOsuProviders(java.util.List p0) { return new java.util.HashMap(); }
    public java.util.Map getMatchingPasspointConfigsForOsuProviders(java.util.Set p0) { return new java.util.HashMap(); }
    public java.util.Map getMatchingScanResults(java.util.List p0, java.util.List p1) { return new java.util.HashMap(); }
    public void getMaxMloAssociationLinkCount(java.util.concurrent.Executor p0, java.util.function.Consumer p1) {}
    public void getMaxMloStrLinkCount(java.util.concurrent.Executor p0, java.util.function.Consumer p1) {}
    public int getMaxNumberOfChannelsPerNetworkSpecifierRequest() { return (meglerProps.get("MaxNumberOfChannelsPerNetworkSpecifierRequest") instanceof Integer ? (Integer) meglerProps.get("MaxNumberOfChannelsPerNetworkSpecifierRequest") : 0); }
    public int getMaxNumberOfNetworkSuggestionsPerApp() { return (meglerProps.get("MaxNumberOfNetworkSuggestionsPerApp") instanceof Integer ? (Integer) meglerProps.get("MaxNumberOfNetworkSuggestionsPerApp") : 0); }
    public int getMaxSignalLevel() { return (meglerProps.get("MaxSignalLevel") instanceof Integer ? (Integer) meglerProps.get("MaxSignalLevel") : 0); }
    public void getMaxSupportedConcurrentTdlsSessions(java.util.concurrent.Executor p0, java.util.function.Consumer p1) {}
    public void getMloMode(java.util.concurrent.Executor p0, java.util.function.Consumer p1) {}
    public void getNetworkSelectionConfig(java.util.concurrent.Executor p0, java.util.function.Consumer p1) {}
    public java.util.List getNetworkSuggestions() { return (meglerProps.get("NetworkSuggestions") != null ? (java.util.List) meglerProps.get("NetworkSuggestions") : new java.util.ArrayList()); }
    public void getNumberOfEnabledTdlsSessions(java.util.concurrent.Executor p0, java.util.function.Consumer p1) {}
    public java.util.Set getOemPrivilegedWifiAdminPackages() { return (meglerProps.get("OemPrivilegedWifiAdminPackages") != null ? (java.util.Set) meglerProps.get("OemPrivilegedWifiAdminPackages") : new java.util.HashSet()); }
    public java.util.List getPasspointConfigurations() { return (meglerProps.get("PasspointConfigurations") != null ? (java.util.List) meglerProps.get("PasspointConfigurations") : new java.util.ArrayList()); }
    public void getPerSsidRoamingModes(java.util.concurrent.Executor p0, java.util.function.Consumer p1) {}
    public java.util.List getPrivilegedConfiguredNetworks() { return getConfiguredNetworks(); }
    public android.net.wifi.WifiConfiguration getPrivilegedConnectedNetwork() { return (android.net.wifi.WifiConfiguration) meglerProps.get("PrivilegedConnectedNetwork"); }
    public java.util.List getScanResults() { return megler.Wifi.results(); }
    public android.net.wifi.SoftApConfiguration getSoftApConfiguration() { return (android.net.wifi.SoftApConfiguration) meglerProps.get("SoftApConfiguration"); }
    public java.util.Set getSsidsAllowlist() { return (meglerProps.get("SsidsAllowlist") != null ? (java.util.Set) meglerProps.get("SsidsAllowlist") : new java.util.HashSet()); }
    public int getStaConcurrencyForMultiInternetMode() { return (meglerProps.get("StaConcurrencyForMultiInternetMode") instanceof Integer ? (Integer) meglerProps.get("StaConcurrencyForMultiInternetMode") : 0); }
    public void getStatsTwtSession(int p0, java.util.concurrent.Executor p1, java.util.function.Consumer p2) {}
    public void getSupportedInterfaceNames(java.util.concurrent.Executor p0, android.os.OutcomeReceiver p1) {}
    public void getSupportedSimultaneousBandCombinations(java.util.concurrent.Executor p0, java.util.function.Consumer p1) {}
    public void getTwtCapabilities(java.util.concurrent.Executor p0, java.util.function.Consumer p1) {}
    public java.util.List getUsableChannels(int p0, int p1) { return new java.util.ArrayList(); }
    public int getVerboseLoggingLevel() { return (meglerProps.get("VerboseLoggingLevel") instanceof Integer ? (Integer) meglerProps.get("VerboseLoggingLevel") : 0); }
    public void getWifiActivityEnergyInfoAsync(java.util.concurrent.Executor p0, android.net.wifi.WifiManager.OnWifiActivityEnergyInfoListener p1) {}
    /*
     * The hotspot's configuration (hidden), which Android always has: its WifiApConfigStore makes a default one until one is set
     * -- "AndroidAP_" and four digits, WPA2 with a random password of twelve characters. Megler has no hotspot to start, and
     * keeps what is set for the process. It answered null, and Android's own Settings (AOSP 9), which names the hotspot after
     * the device (About phone > Device name: DeviceNamePreferenceController.setTetherSsidName sets its SSID), ended there on
     * the NullPointerException.
     */
    private static android.net.wifi.WifiConfiguration sApConfig;
    public android.net.wifi.WifiConfiguration getWifiApConfiguration() {
        synchronized (WifiManager.class) {
            if (sApConfig == null) {
                android.net.wifi.WifiConfiguration c = new android.net.wifi.WifiConfiguration();
                c.SSID = "AndroidAP_" + (1000 + new java.util.Random().nextInt(9000));
                c.allowedKeyManagement.set(android.net.wifi.WifiConfiguration.KeyMgmt.WPA2_PSK);
                String uuid = java.util.UUID.randomUUID().toString();
                c.preSharedKey = uuid.substring(0, 8) + uuid.substring(9, 13);
                sApConfig = c;
            }
            return new android.net.wifi.WifiConfiguration(sApConfig);
        }
    }
    public int getWifiApState() { return (meglerProps.get("WifiApState") instanceof Integer ? (Integer) meglerProps.get("WifiApState") : 0); }
    public java.util.List getWifiConfigForMatchedNetworkSuggestionsSharedWithUser(java.util.List p0) { return new java.util.ArrayList(); }
    /* On, as the phone on Wi-Fi is; off where the shell says the radio is switched off. */
    public int getWifiState() { return megler.Wifi.state() == megler.WifiNative.OFF ? WIFI_STATE_DISABLED : WIFI_STATE_ENABLED; }
    public boolean initializeMulticastFiltering() { return false; }
    public boolean is24GHzBandSupported() { return (meglerProps.get("24GHzBandSupported") instanceof Boolean ? (Boolean) meglerProps.get("24GHzBandSupported") : false); }
    public boolean is5GHzBandSupported() { return (meglerProps.get("5GHzBandSupported") instanceof Boolean ? (Boolean) meglerProps.get("5GHzBandSupported") : false); }
    public boolean is60GHzBandSupported() { return (meglerProps.get("60GHzBandSupported") instanceof Boolean ? (Boolean) meglerProps.get("60GHzBandSupported") : false); }
    public boolean is6GHzBandSupported() { return (meglerProps.get("6GHzBandSupported") instanceof Boolean ? (Boolean) meglerProps.get("6GHzBandSupported") : false); }
    public boolean isAggressiveRoamingModeSupported() { return (meglerProps.get("AggressiveRoamingModeSupported") instanceof Boolean ? (Boolean) meglerProps.get("AggressiveRoamingModeSupported") : false); }
    public boolean isApMacRandomizationSupported() { return (meglerProps.get("ApMacRandomizationSupported") instanceof Boolean ? (Boolean) meglerProps.get("ApMacRandomizationSupported") : false); }
    public boolean isAutoWakeupEnabled() { return (meglerProps.get("AutoWakeupEnabled") instanceof Boolean ? (Boolean) meglerProps.get("AutoWakeupEnabled") : false); }
    public boolean isBridgedApConcurrencySupported() { return (meglerProps.get("BridgedApConcurrencySupported") instanceof Boolean ? (Boolean) meglerProps.get("BridgedApConcurrencySupported") : false); }
    public boolean isCarrierNetworkOffloadEnabled(int p0, boolean p1) { return false; }
    public boolean isConnectedMacRandomizationSupported() { return (meglerProps.get("ConnectedMacRandomizationSupported") instanceof Boolean ? (Boolean) meglerProps.get("ConnectedMacRandomizationSupported") : false); }
    public boolean isD2dSupportedWhenInfraStaDisabled() { return (meglerProps.get("D2dSupportedWhenInfraStaDisabled") instanceof Boolean ? (Boolean) meglerProps.get("D2dSupportedWhenInfraStaDisabled") : false); }
    public boolean isDecoratedIdentitySupported() { return (meglerProps.get("DecoratedIdentitySupported") instanceof Boolean ? (Boolean) meglerProps.get("DecoratedIdentitySupported") : false); }
    public boolean isDefaultCoexAlgorithmEnabled() { return (meglerProps.get("DefaultCoexAlgorithmEnabled") instanceof Boolean ? (Boolean) meglerProps.get("DefaultCoexAlgorithmEnabled") : false); }
    public boolean isDeviceToApRttSupported() { return (meglerProps.get("DeviceToApRttSupported") instanceof Boolean ? (Boolean) meglerProps.get("DeviceToApRttSupported") : false); }
    public boolean isDeviceToDeviceRttSupported() { return (meglerProps.get("DeviceToDeviceRttSupported") instanceof Boolean ? (Boolean) meglerProps.get("DeviceToDeviceRttSupported") : false); }
    public boolean isDualBandSimultaneousSupported() { return (meglerProps.get("DualBandSimultaneousSupported") instanceof Boolean ? (Boolean) meglerProps.get("DualBandSimultaneousSupported") : false); }
    public boolean isEasyConnectDppAkmSupported() { return (meglerProps.get("EasyConnectDppAkmSupported") instanceof Boolean ? (Boolean) meglerProps.get("EasyConnectDppAkmSupported") : false); }
    public boolean isEasyConnectEnrolleeResponderModeSupported() { return (meglerProps.get("EasyConnectEnrolleeResponderModeSupported") instanceof Boolean ? (Boolean) meglerProps.get("EasyConnectEnrolleeResponderModeSupported") : false); }
    public boolean isEasyConnectSupported() { return (meglerProps.get("EasyConnectSupported") instanceof Boolean ? (Boolean) meglerProps.get("EasyConnectSupported") : false); }
    public boolean isEnhancedOpenSupported() { return (meglerProps.get("EnhancedOpenSupported") instanceof Boolean ? (Boolean) meglerProps.get("EnhancedOpenSupported") : false); }
    public boolean isEnhancedPowerReportingSupported() { return (meglerProps.get("EnhancedPowerReportingSupported") instanceof Boolean ? (Boolean) meglerProps.get("EnhancedPowerReportingSupported") : false); }
    public boolean isLowLatencyModeSupported() { return (meglerProps.get("LowLatencyModeSupported") instanceof Boolean ? (Boolean) meglerProps.get("LowLatencyModeSupported") : false); }
    public boolean isMakeBeforeBreakWifiSwitchingSupported() { return (meglerProps.get("MakeBeforeBreakWifiSwitchingSupported") instanceof Boolean ? (Boolean) meglerProps.get("MakeBeforeBreakWifiSwitchingSupported") : false); }
    public boolean isMulticastEnabled() { return (meglerProps.get("MulticastEnabled") instanceof Boolean ? (Boolean) meglerProps.get("MulticastEnabled") : false); }
    public boolean isOffChannelTdlsSupported() { return (meglerProps.get("OffChannelTdlsSupported") instanceof Boolean ? (Boolean) meglerProps.get("OffChannelTdlsSupported") : false); }
    public void isOpenNetworkNotifierEnabled(java.util.concurrent.Executor p0, java.util.function.Consumer p1) {}
    public boolean isP2pSupported() { return (meglerProps.get("P2pSupported") instanceof Boolean ? (Boolean) meglerProps.get("P2pSupported") : false); }
    public boolean isPasspointSupported() { return (meglerProps.get("PasspointSupported") instanceof Boolean ? (Boolean) meglerProps.get("PasspointSupported") : false); }
    public boolean isPasspointTermsAndConditionsSupported() { return (meglerProps.get("PasspointTermsAndConditionsSupported") instanceof Boolean ? (Boolean) meglerProps.get("PasspointTermsAndConditionsSupported") : false); }
    public boolean isPortableHotspotSupported() { return (meglerProps.get("PortableHotspotSupported") instanceof Boolean ? (Boolean) meglerProps.get("PortableHotspotSupported") : false); }
    public boolean isPreferredNetworkOffloadSupported() { return (meglerProps.get("PreferredNetworkOffloadSupported") instanceof Boolean ? (Boolean) meglerProps.get("PreferredNetworkOffloadSupported") : false); }
    public boolean isScanAlwaysAvailable() { return false; }
    public boolean isScanThrottleEnabled() { return false; }
    public boolean isStaApConcurrencySupported() { return (meglerProps.get("StaApConcurrencySupported") instanceof Boolean ? (Boolean) meglerProps.get("StaApConcurrencySupported") : false); }
    public boolean isStaBridgedApConcurrencySupported() { return (meglerProps.get("StaBridgedApConcurrencySupported") instanceof Boolean ? (Boolean) meglerProps.get("StaBridgedApConcurrencySupported") : false); }
    public boolean isStaConcurrencyForLocalOnlyConnectionsSupported() { return (meglerProps.get("StaConcurrencyForLocalOnlyConnectionsSupported") instanceof Boolean ? (Boolean) meglerProps.get("StaConcurrencyForLocalOnlyConnectionsSupported") : false); }
    public boolean isStaConcurrencyForMultiInternetSupported() { return (meglerProps.get("StaConcurrencyForMultiInternetSupported") instanceof Boolean ? (Boolean) meglerProps.get("StaConcurrencyForMultiInternetSupported") : false); }
    public boolean isStaConcurrencyForRestrictedConnectionsSupported() { return (meglerProps.get("StaConcurrencyForRestrictedConnectionsSupported") instanceof Boolean ? (Boolean) meglerProps.get("StaConcurrencyForRestrictedConnectionsSupported") : false); }
    public void isTdlsOperationCurrentlyAvailable(java.util.concurrent.Executor p0, java.util.function.Consumer p1) {}
    public boolean isTdlsSupported() { return (meglerProps.get("TdlsSupported") instanceof Boolean ? (Boolean) meglerProps.get("TdlsSupported") : false); }
    public boolean isThirdPartyAppEnablingWifiConfirmationDialogEnabled() { return (meglerProps.get("ThirdPartyAppEnablingWifiConfirmationDialogEnabled") instanceof Boolean ? (Boolean) meglerProps.get("ThirdPartyAppEnablingWifiConfirmationDialogEnabled") : false); }
    public boolean isTidToLinkMappingNegotiationSupported() { return (meglerProps.get("TidToLinkMappingNegotiationSupported") instanceof Boolean ? (Boolean) meglerProps.get("TidToLinkMappingNegotiationSupported") : false); }
    public boolean isTlsMinimumVersionSupported() { return (meglerProps.get("TlsMinimumVersionSupported") instanceof Boolean ? (Boolean) meglerProps.get("TlsMinimumVersionSupported") : false); }
    public boolean isTlsV13Supported() { return (meglerProps.get("TlsV13Supported") instanceof Boolean ? (Boolean) meglerProps.get("TlsV13Supported") : false); }
    public boolean isTrustOnFirstUseSupported() { return (meglerProps.get("TrustOnFirstUseSupported") instanceof Boolean ? (Boolean) meglerProps.get("TrustOnFirstUseSupported") : false); }
    public boolean isUsdPublisherSupported() { return (meglerProps.get("UsdPublisherSupported") instanceof Boolean ? (Boolean) meglerProps.get("UsdPublisherSupported") : false); }
    public boolean isUsdSubscriberSupported() { return (meglerProps.get("UsdSubscriberSupported") instanceof Boolean ? (Boolean) meglerProps.get("UsdSubscriberSupported") : false); }
    public boolean isVerboseLoggingEnabled() { return (meglerProps.get("VerboseLoggingEnabled") instanceof Boolean ? (Boolean) meglerProps.get("VerboseLoggingEnabled") : false); }
    public boolean isWapiSupported() { return (meglerProps.get("WapiSupported") instanceof Boolean ? (Boolean) meglerProps.get("WapiSupported") : false); }
    public boolean isWepSupported() { return (meglerProps.get("WepSupported") instanceof Boolean ? (Boolean) meglerProps.get("WepSupported") : false); }
    public boolean isWifiApEnabled() { return (meglerProps.get("WifiApEnabled") instanceof Boolean ? (Boolean) meglerProps.get("WifiApEnabled") : false); }
    public boolean isWifiAwareSupported() { return (meglerProps.get("WifiAwareSupported") instanceof Boolean ? (Boolean) meglerProps.get("WifiAwareSupported") : false); }
    public boolean isWifiDisplayR2Supported() { return (meglerProps.get("WifiDisplayR2Supported") instanceof Boolean ? (Boolean) meglerProps.get("WifiDisplayR2Supported") : false); }
    public boolean isWifiEnabled() { return getWifiState() == WIFI_STATE_ENABLED; }
    public boolean isWifiPasspointEnabled() { return (meglerProps.get("WifiPasspointEnabled") instanceof Boolean ? (Boolean) meglerProps.get("WifiPasspointEnabled") : false); }
    public boolean isWifiScannerSupported() { return (meglerProps.get("WifiScannerSupported") instanceof Boolean ? (Boolean) meglerProps.get("WifiScannerSupported") : false); }
    public boolean isWifiStandardSupported(int p0) { return false; }
    public boolean isWpa3SaeH2eSupported() { return (meglerProps.get("Wpa3SaeH2eSupported") instanceof Boolean ? (Boolean) meglerProps.get("Wpa3SaeH2eSupported") : false); }
    public boolean isWpa3SaePublicKeySupported() { return (meglerProps.get("Wpa3SaePublicKeySupported") instanceof Boolean ? (Boolean) meglerProps.get("Wpa3SaePublicKeySupported") : false); }
    public boolean isWpa3SaeSupported() { return (meglerProps.get("Wpa3SaeSupported") instanceof Boolean ? (Boolean) meglerProps.get("Wpa3SaeSupported") : false); }
    public boolean isWpa3SuiteBSupported() { return (meglerProps.get("Wpa3SuiteBSupported") instanceof Boolean ? (Boolean) meglerProps.get("Wpa3SuiteBSupported") : false); }
    public boolean isWpaPersonalSupported() { return (meglerProps.get("WpaPersonalSupported") instanceof Boolean ? (Boolean) meglerProps.get("WpaPersonalSupported") : false); }
    public int matchProviderWithCurrentNetwork(java.lang.String p0) { return 0; }
    public void notifyMinimumRequiredWifiSecurityLevelChanged(int p0) {}
    public void notifyWifiSsidPolicyChanged(android.app.admin.WifiSsidPolicy p0) {}
    public boolean pingSupplicant() { return false; }
    public void queryAutojoinGlobal(java.util.concurrent.Executor p0, java.util.function.Consumer p1) {}
    public void queryD2dAllowedWhenInfraStaDisabled(java.util.concurrent.Executor p0, java.util.function.Consumer p1) {}
    public void queryLastConfiguredTetheredApPassphraseSinceBoot(java.util.concurrent.Executor p0, java.util.function.Consumer p1) {}
    public void queryPasspointIcon(long p0, java.lang.String p1) {}
    public void queryPrivilegedConfiguredNetworks(java.util.concurrent.Executor p0, android.os.OutcomeReceiver p1) {}
    public void querySendDhcpHostnameRestriction(java.util.concurrent.Executor p0, java.util.function.IntConsumer p1) {}
    public void queryWepAllowed(java.util.concurrent.Executor p0, java.util.function.Consumer p1) {}
    public boolean reassociate() { return false; }
    public boolean reconnect() { return false; }
    public void refreshMacRandomization(int p0) {}
    public void registerActiveCountryCodeChangedCallback(java.util.concurrent.Executor p0, android.net.wifi.WifiManager.ActiveCountryCodeChangedCallback p1) {}
    public void registerCoexCallback(java.util.concurrent.Executor p0, android.net.wifi.WifiManager.CoexCallback p1) {}
    public void registerLocalOnlyHotspotSoftApCallback(java.util.concurrent.Executor p0, android.net.wifi.WifiManager.SoftApCallback p1) {}
    public void registerNetworkRequestMatchCallback(java.util.concurrent.Executor p0, android.net.wifi.WifiManager.NetworkRequestMatchCallback p1) {}
    public void registerScanResultsCallback(java.util.concurrent.Executor p0, android.net.wifi.WifiManager.ScanResultsCallback p1) { megler.Wifi.register(p0, p1); }
    public void registerSoftApCallback(java.util.concurrent.Executor p0, android.net.wifi.WifiManager.SoftApCallback p1) {}
    public void registerSubsystemRestartTrackingCallback(java.util.concurrent.Executor p0, android.net.wifi.WifiManager.SubsystemRestartTrackingCallback p1) {}
    public void registerTrafficStateCallback(java.util.concurrent.Executor p0, android.net.wifi.WifiManager.TrafficStateCallback p1) {}
    public void removeAllQosPolicies() {}
    public void removeAppState(int p0, java.lang.String p1) {}
    public void removeCustomDhcpOptions(android.net.wifi.WifiSsid p0, byte[] p1) {}
    public void removeLocalOnlyConnectionFailureListener(android.net.wifi.WifiManager.LocalOnlyConnectionFailureListener p0) {}
    public boolean removeNetwork(int p0) { return false; }
    public int removeNetworkSuggestions(java.util.List p0) { return 0; }
    public int removeNetworkSuggestions(java.util.List p0, int p1) { return 0; }
    public boolean removeNonCallerConfiguredNetworks() { return false; }
    public void removeOnWifiUsabilityStatsListener(android.net.wifi.WifiManager.OnWifiUsabilityStatsListener p0) {}
    public void removePasspointConfiguration(java.lang.String p0) {}
    public void removePerSsidRoamingMode(android.net.wifi.WifiSsid p0) {}
    public void removeQosPolicies(int[] p0) {}
    public void removeRestrictAutoJoinToSubIdCallback(android.net.wifi.WifiManager.RestrictAutoJoinToSubIdCallback p0) {}
    public void removeSuggestionConnectionStatusListener(android.net.wifi.WifiManager.SuggestionConnectionStatusListener p0) {}
    public void removeSuggestionUserApprovalStatusListener(android.net.wifi.WifiManager.SuggestionUserApprovalStatusListener p0) {}
    public void removeWifiLowLatencyLockListener(android.net.wifi.WifiManager.WifiLowLatencyLockListener p0) {}
    public void removeWifiNetworkStateChangedListener(android.net.wifi.WifiManager.WifiNetworkStateChangedListener p0) {}
    public void removeWifiStateChangedListener(android.net.wifi.WifiManager.WifiStateChangedListener p0) {}
    public void removeWifiVerboseLoggingStatusChangedListener(android.net.wifi.WifiManager.WifiVerboseLoggingStatusChangedListener p0) {}
    public void replyToP2pInvitationReceivedDialog(int p0, boolean p1, java.lang.String p2) {}
    public void replyToSimpleDialog(int p0, int p1) {}
    public void reportCreateInterfaceImpact(int p0, boolean p1, java.util.concurrent.Executor p2, java.util.function.BiConsumer p3) {}
    public void restartWifiSubsystem() {}
    public void restoreBackupData(byte[] p0) {}
    public android.net.wifi.SoftApConfiguration restoreSoftApBackupData(byte[] p0) { return null; }
    public void restoreSupplicantBackupData(byte[] p0, byte[] p1) {}
    public void restoreWifiBackupData(byte[] p0) {}
    public byte[] retrieveBackupData() { return null; }
    public byte[] retrieveSoftApBackupData() { return null; }
    public void retrieveWifiBackupData(java.util.concurrent.Executor p0, java.util.function.Consumer p1) {}
    public void save(android.net.wifi.WifiConfiguration p0, android.net.wifi.WifiManager.ActionListener p1) {}
    public boolean saveConfiguration() { return false; }
    public void setAutoWakeupEnabled(boolean p0) { meglerProps.put("AutoWakeupEnabled", Boolean.valueOf(p0)); }
    public void setAutojoinDisallowedSecurityTypes(int[] p0) { meglerProps.put("AutojoinDisallowedSecurityTypes", p0); }
    public void setCarrierNetworkOffloadEnabled(int p0, boolean p1, boolean p2) {}
    public void setCoexUnsafeChannels(java.util.List p0, int p1) {}
    public void setD2dAllowedWhenInfraStaDisabled(boolean p0) { meglerProps.put("D2dAllowedWhenInfraStaDisabled", Boolean.valueOf(p0)); }
    public void setDefaultCountryCode(java.lang.String p0) { meglerProps.put("DefaultCountryCode", p0); }
    public void setDeviceMobilityState(int p0) { meglerProps.put("DeviceMobilityState", Integer.valueOf(p0)); }
    public void setEmergencyScanRequestInProgress(boolean p0) { meglerProps.put("EmergencyScanRequestInProgress", Boolean.valueOf(p0)); }
    public boolean setEnableAutoJoinWhenAssociated(boolean p0) { return false; }
    public void setExternalPnoScanRequest(java.util.List p0, int[] p1, java.util.concurrent.Executor p2, android.net.wifi.WifiManager.PnoScanResultsCallback p3) {}
    public void setLinkLayerStatsPollingInterval(int p0) { meglerProps.put("LinkLayerStatsPollingInterval", Integer.valueOf(p0)); }
    public void setMacRandomizationSettingPasspointEnabled(java.lang.String p0, boolean p1) {}
    public void setMloMode(int p0, java.util.concurrent.Executor p1, java.util.function.Consumer p2) {}
    public void setNetworkSelectionConfig(android.net.wifi.WifiNetworkSelectionConfig p0) { meglerProps.put("NetworkSelectionConfig", p0); }
    public void setOneShotScreenOnConnectivityScanDelayMillis(int p0) { meglerProps.put("OneShotScreenOnConnectivityScanDelayMillis", Integer.valueOf(p0)); }
    public void setOpenNetworkNotifierEnabled(boolean p0) { meglerProps.put("OpenNetworkNotifierEnabled", Boolean.valueOf(p0)); }
    public void setOverrideCountryCode(java.lang.String p0) { meglerProps.put("OverrideCountryCode", p0); }
    public void setPasspointMeteredOverride(java.lang.String p0, int p1) {}
    public void setPerSsidRoamingMode(android.net.wifi.WifiSsid p0, int p1) {}
    public void setPnoScanEnabled(boolean p0, boolean p1) {}
    public void setPnoScanState(int p0) { meglerProps.put("PnoScanState", Integer.valueOf(p0)); }
    public void setScanAlwaysAvailable(boolean p0) { meglerProps.put("ScanAlwaysAvailable", Boolean.valueOf(p0)); }
    public void setScanThrottleEnabled(boolean p0) { meglerProps.put("ScanThrottleEnabled", Boolean.valueOf(p0)); }
    public void setScreenOffScanSchedule(android.net.wifi.WifiManager.ScreenOffScanSchedule p0) { meglerProps.put("ScreenOffScanSchedule", p0); }
    public void setScreenOnScanSchedule(java.util.List p0) { meglerProps.put("ScreenOnScanSchedule", p0); }
    public void setSendDhcpHostnameRestriction(int p0) { meglerProps.put("SendDhcpHostnameRestriction", Integer.valueOf(p0)); }
    public boolean setSoftApConfiguration(android.net.wifi.SoftApConfiguration p0) { return false; }
    public void setSsidsAllowlist(java.util.Set p0) { meglerProps.put("SsidsAllowlist", p0); }
    public boolean setStaConcurrencyForMultiInternetMode(int p0) { return false; }
    public void setTdlsEnabled(java.net.InetAddress p0, boolean p1) {}
    public void setTdlsEnabled(java.net.InetAddress p0, boolean p1, java.util.concurrent.Executor p2, java.util.function.Consumer p3) {}
    public void setTdlsEnabledWithMacAddress(java.lang.String p0, boolean p1) {}
    public void setTdlsEnabledWithMacAddress(java.lang.String p0, boolean p1, java.util.concurrent.Executor p2, java.util.function.Consumer p3) {}
    public void setThirdPartyAppEnablingWifiConfirmationDialogEnabled(boolean p0) { meglerProps.put("ThirdPartyAppEnablingWifiConfirmationDialogEnabled", Boolean.valueOf(p0)); }
    public void setVerboseLoggingEnabled(boolean p0) { meglerProps.put("VerboseLoggingEnabled", Boolean.valueOf(p0)); }
    public void setVerboseLoggingLevel(int p0) { meglerProps.put("VerboseLoggingLevel", Integer.valueOf(p0)); }
    public void setWepAllowed(boolean p0) { meglerProps.put("WepAllowed", Boolean.valueOf(p0)); }
    public boolean setWifiApConfiguration(android.net.wifi.WifiConfiguration p0) {
        if (p0 == null) return false;
        synchronized (WifiManager.class) { sApConfig = new android.net.wifi.WifiConfiguration(p0); }
        return true;
    }
    public boolean setWifiConnectedNetworkScorer(java.util.concurrent.Executor p0, android.net.wifi.WifiManager.WifiConnectedNetworkScorer p1) { return false; }
    /*
     * The radio turned on or off, as Android's setWifiEnabled does it for Android's own Settings and an app before Android 10:
     * asked of Windows' (megler.WifiNative.power, which may ask the user first) on a thread of its own, true said at once as
     * Android says it of a request taken, and WIFI_STATE_CHANGED_ACTION sent as Android's Wi-Fi service sends it -- ENABLING
     * or DISABLING, then the state the radio is in. An app that targets Android 10 or later is told false, as there.
     */
    public boolean setWifiEnabled(final boolean p0) {
        if (megler.Manifest.targetSdk >= 29 && !megler.Native.platformApp()) return false;
        final int before = getWifiState(), between = p0 ? WIFI_STATE_ENABLING : WIFI_STATE_DISABLING;
        if (before == (p0 ? WIFI_STATE_ENABLED : WIFI_STATE_DISABLED)) return true;
        megler.Broadcasts.wifiStateChanged(between, before);
        new Thread(() -> {
            megler.WifiNative.power(p0);
            megler.Wifi.forget();
            megler.Broadcasts.wifiStateChanged(getWifiState(), between);
        }, "WifiPower").start();
        return true;
    }
    public void setWifiPasspointEnabled(boolean p0) { meglerProps.put("WifiPasspointEnabled", Boolean.valueOf(p0)); }
    public boolean setWifiScoringEnabled(boolean p0) { return false; }
    public void setupTwtSession(android.net.wifi.twt.TwtRequest p0, java.util.concurrent.Executor p1, android.net.wifi.twt.TwtSessionCallback p2) {}
    public void startEasyConnectAsConfiguratorInitiator(java.lang.String p0, int p1, int p2, java.util.concurrent.Executor p3, android.net.wifi.EasyConnectStatusCallback p4) {}
    public void startEasyConnectAsEnrolleeInitiator(java.lang.String p0, java.util.concurrent.Executor p1, android.net.wifi.EasyConnectStatusCallback p2) {}
    public void startEasyConnectAsEnrolleeResponder(java.lang.String p0, int p1, java.util.concurrent.Executor p2, android.net.wifi.EasyConnectStatusCallback p3) {}
    public void startLocalOnlyHotspot(android.net.wifi.SoftApConfiguration p0, java.util.concurrent.Executor p1, android.net.wifi.WifiManager.LocalOnlyHotspotCallback p2) {}
    public void startLocalOnlyHotspot(android.net.wifi.WifiManager.LocalOnlyHotspotCallback p0, android.os.Handler p1) {}
    public void startLocalOnlyHotspotWithConfiguration(android.net.wifi.SoftApConfiguration p0, java.util.concurrent.Executor p1, android.net.wifi.WifiManager.LocalOnlyHotspotCallback p2) {}
    public void startRestrictingAutoJoinToSubscriptionId(int p0) {}
    public boolean startScan() { return megler.Wifi.startScan(); }
    public boolean startScan(android.os.WorkSource p0) { return megler.Wifi.startScan(); }
    public boolean startSoftAp(android.net.wifi.WifiConfiguration p0) { return false; }
    public void startSubscriptionProvisioning(android.net.wifi.hotspot2.OsuProvider p0, java.util.concurrent.Executor p1, android.net.wifi.hotspot2.ProvisioningCallback p2) {}
    public void startTetheredHotspot(android.net.TetheringManager.TetheringRequest p0, java.util.concurrent.Executor p1, android.net.wifi.WifiManager.SoftApCallback p2) {}
    public boolean startTetheredHotspot(android.net.wifi.SoftApConfiguration p0) { return false; }
    public void startWps(android.net.wifi.WpsInfo p0, android.net.wifi.WifiManager.WpsCallback p1) {}
    public void stopEasyConnectSession() {}
    public void stopRestrictingAutoJoinToSubscriptionId() {}
    public boolean stopSoftAp() { return false; }
    public void storeCapturedData(java.util.concurrent.Executor p0, java.util.function.IntConsumer p1, int p2, boolean p3, long p4, long p5) {}
    public void teardownTwtSession(int p0) {}
    public void unregisterActiveCountryCodeChangedCallback(android.net.wifi.WifiManager.ActiveCountryCodeChangedCallback p0) {}
    public void unregisterCoexCallback(android.net.wifi.WifiManager.CoexCallback p0) {}
    public void unregisterLocalOnlyHotspotObserver() {}
    public void unregisterLocalOnlyHotspotSoftApCallback(android.net.wifi.WifiManager.SoftApCallback p0) {}
    public void unregisterNetworkRequestMatchCallback(android.net.wifi.WifiManager.NetworkRequestMatchCallback p0) {}
    public void unregisterScanResultsCallback(android.net.wifi.WifiManager.ScanResultsCallback p0) { megler.Wifi.unregister(p0); }
    public void unregisterSoftApCallback(android.net.wifi.WifiManager.SoftApCallback p0) {}
    public void unregisterSubsystemRestartTrackingCallback(android.net.wifi.WifiManager.SubsystemRestartTrackingCallback p0) {}
    public void unregisterTrafficStateCallback(android.net.wifi.WifiManager.TrafficStateCallback p0) {}
    public void updateInterfaceIpState(java.lang.String p0, int p1) {}
    public int updateNetwork(android.net.wifi.WifiConfiguration p0) { return 0; }
    public void updateWifiUsabilityScore(int p0, int p1, int p2) {}
    public boolean validateSoftApConfiguration(android.net.wifi.SoftApConfiguration p0) { return false; }
    public void watchLocalOnlyHotspot(android.net.wifi.WifiManager.LocalOnlyHotspotObserver p0, android.os.Handler p1) {}
    WifiManager() { this((android.content.Context) null, (android.net.wifi.IWifiManager) null); }
    public interface ActionListener {
        int FAILURE_BUSY = 2;
        int FAILURE_INTERNAL_ERROR = 0;
        int FAILURE_INVALID_ARGS = 3;
        int FAILURE_IN_PROGRESS = 1;
        int FAILURE_NOT_AUTHORIZED = 4;
        void onFailure(int p0);
        void onSuccess();
    }
    public interface ActiveCountryCodeChangedCallback {
        void onActiveCountryCodeChanged(java.lang.String p0);
        void onCountryCodeInactive();
    }
    public static final class AddNetworkResult implements android.os.Parcelable {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public static final android.os.Parcelable.Creator CREATOR = megler.Parcels.kept(android.net.wifi.WifiManager.AddNetworkResult.class);
        public static final int STATUS_ADD_PASSPOINT_FAILURE = 3;
        public static final int STATUS_ADD_WIFI_CONFIG_FAILURE = 4;
        public static final int STATUS_FAILURE_UNKNOWN = 1;
        public static final int STATUS_FAILURE_UPDATE_NETWORK_KEYS = 9;
        public static final int STATUS_INVALID_CONFIGURATION = 5;
        public static final int STATUS_INVALID_CONFIGURATION_ENTERPRISE = 10;
        public static final int STATUS_NO_PERMISSION = 2;
        public static final int STATUS_NO_PERMISSION_MODIFY_CONFIG = 6;
        public static final int STATUS_NO_PERMISSION_MODIFY_MAC_RANDOMIZATION = 8;
        public static final int STATUS_NO_PERMISSION_MODIFY_PROXY_SETTING = 7;
        public static int STATUS_SUCCESS;
        public int networkId;
        public int statusCode;
        public AddNetworkResult(int p0, int p1) {}
        public int describeContents() { return 0; }
        public void writeToParcel(android.os.Parcel p0, int p1) { megler.Parcels.write(p0, this); }
        AddNetworkResult() { this((int) 0, (int) 0); }
    }
    public static abstract class CoexCallback {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public CoexCallback() {}
        public abstract void onCoexUnsafeChannelsChanged(java.util.List p0, int p1);
    }
    public static class InterfaceCreationImpact {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public InterfaceCreationImpact(int p0, java.util.Set p1) {}
        public int getInterfaceType() { return (meglerProps.get("InterfaceType") instanceof Integer ? (Integer) meglerProps.get("InterfaceType") : 0); }
        public java.util.Set getPackages() { return (meglerProps.get("Packages") != null ? (java.util.Set) meglerProps.get("Packages") : new java.util.HashSet()); }
        InterfaceCreationImpact() { this((int) 0, (java.util.Set) null); }
    }
    public interface LocalOnlyConnectionFailureListener {
        void onConnectionFailed(android.net.wifi.WifiNetworkSpecifier p0, int p1);
    }
    public static class LocalOnlyHotspotCallback {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public static final int ERROR_GENERIC = 2;
        public static final int ERROR_INCOMPATIBLE_MODE = 3;
        public static final int ERROR_NO_CHANNEL = 1;
        public static final int ERROR_TETHERING_DISALLOWED = 4;
        public static int REQUEST_REGISTERED;
        public LocalOnlyHotspotCallback() {}
        public void onFailed(int p0) {}
        public void onStarted(android.net.wifi.WifiManager.LocalOnlyHotspotReservation p0) {}
        public void onStopped() {}
    }
    public static class LocalOnlyHotspotObserver {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public LocalOnlyHotspotObserver() {}
        public void onRegistered(android.net.wifi.WifiManager.LocalOnlyHotspotSubscription p0) {}
        public void onStarted(android.net.wifi.SoftApConfiguration p0) {}
        public void onStopped() {}
    }
    public static class LocalOnlyHotspotReservation implements java.lang.AutoCloseable {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public LocalOnlyHotspotReservation(android.net.wifi.WifiManager p0, android.net.wifi.SoftApConfiguration p1) {}
        public void close() {}
        protected void finalize() {}
        public android.net.wifi.SoftApConfiguration getSoftApConfiguration() { return (android.net.wifi.SoftApConfiguration) meglerProps.get("SoftApConfiguration"); }
        public android.net.wifi.WifiConfiguration getWifiConfiguration() { return (android.net.wifi.WifiConfiguration) meglerProps.get("WifiConfiguration"); }
        LocalOnlyHotspotReservation() { this((android.net.wifi.WifiManager) null, (android.net.wifi.SoftApConfiguration) null); }
    }
    public static class LocalOnlyHotspotSubscription implements java.lang.AutoCloseable {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public LocalOnlyHotspotSubscription(android.net.wifi.WifiManager p0) {}
        public void close() {}
        protected void finalize() {}
        LocalOnlyHotspotSubscription() { this((android.net.wifi.WifiManager) null); }
    }
    public static class MulticastLock {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        /* nothing to hold the radio awake for here: counted, as the platform's, so isHeld answers */
        private int count; private boolean counted = true;
        public synchronized void acquire() { count = counted ? count + 1 : 1; }
        protected void finalize() {}
        public synchronized boolean isHeld() { return count > 0; }
        public synchronized void release() { if (count > 0) count = counted ? count - 1 : 0; else if (counted) throw new RuntimeException("MulticastLock under-locked"); }
        public synchronized void setReferenceCounted(boolean p0) { counted = p0; }
        protected MulticastLock() {}
    }
    public interface NetworkRequestMatchCallback {
        default void onAbort() {}
        default void onMatch(java.util.List p0) {}
        default void onUserSelectionCallbackRegistration(android.net.wifi.WifiManager.NetworkRequestUserSelectionCallback p0) {}
        default void onUserSelectionConnectFailure(android.net.wifi.WifiConfiguration p0) {}
        default void onUserSelectionConnectSuccess(android.net.wifi.WifiConfiguration p0) {}
    }
    public interface NetworkRequestUserSelectionCallback {
        default void reject() {}
        default void select(android.net.wifi.WifiConfiguration p0) {}
    }
    public interface OnWifiActivityEnergyInfoListener {
        void onWifiActivityEnergyInfo(android.os.connectivity.WifiActivityEnergyInfo p0);
    }
    public interface OnWifiUsabilityStatsListener {
        void onWifiUsabilityStats(int p0, boolean p1, android.net.wifi.WifiUsabilityStatsEntry p2);
    }
    public interface PnoScanResultsCallback {
        int REGISTER_PNO_CALLBACK_ALREADY_REGISTERED = 1;
        int REGISTER_PNO_CALLBACK_PNO_NOT_SUPPORTED = 3;
        int REGISTER_PNO_CALLBACK_RESOURCE_BUSY = 2;
        int REGISTER_PNO_CALLBACK_UNKNOWN = 0;
        int REMOVE_PNO_CALLBACK_RESULTS_DELIVERED = 1;
        int REMOVE_PNO_CALLBACK_UNKNOWN = 0;
        int REMOVE_PNO_CALLBACK_UNREGISTERED = 2;
        void onRegisterFailed(int p0);
        void onRegisterSuccess();
        void onRemoved(int p0);
        void onScanResultsAvailable(java.util.List p0);
    }
    public interface RestrictAutoJoinToSubIdCallback {
        void onRestrictionStarted(int p0);
        void onRestrictionStopped();
    }
    public static abstract class ScanResultsCallback {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public ScanResultsCallback() {}
        public abstract void onScanResultsAvailable();
    }
    public interface ScoreUpdateObserver {
        default void blocklistCurrentBssid(int p0) {}
        void notifyScoreUpdate(int p0, int p1);
        default void notifyStatusUpdate(int p0, boolean p1) {}
        default void requestNudOperation(int p0) {}
        void triggerUpdateOfWifiUsabilityStats(int p0);
    }
    public static class ScreenOffScanSchedule {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public java.time.Duration getMovingScanInterval() { return (java.time.Duration) meglerProps.get("MovingScanInterval"); }
        public int getScanIterations() { return (meglerProps.get("ScanIterations") instanceof Integer ? (Integer) meglerProps.get("ScanIterations") : 0); }
        public int getScanMultiplier() { return (meglerProps.get("ScanMultiplier") instanceof Integer ? (Integer) meglerProps.get("ScanMultiplier") : 0); }
        public java.time.Duration getStationaryScanInterval() { return (java.time.Duration) meglerProps.get("StationaryScanInterval"); }
        protected ScreenOffScanSchedule() {}
        public static final class Builder {
            private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
            public Builder() {}
            public android.net.wifi.WifiManager.ScreenOffScanSchedule build() { android.net.wifi.WifiManager.ScreenOffScanSchedule x = new android.net.wifi.WifiManager.ScreenOffScanSchedule(); x.meglerProps.putAll(meglerProps); return x; }
            public android.net.wifi.WifiManager.ScreenOffScanSchedule.Builder setMovingScanInterval(java.time.Duration p0) { meglerProps.put("MovingScanInterval", p0); return this; }
            public android.net.wifi.WifiManager.ScreenOffScanSchedule.Builder setScanIterations(int p0) { meglerProps.put("ScanIterations", Integer.valueOf(p0)); return this; }
            public android.net.wifi.WifiManager.ScreenOffScanSchedule.Builder setScanMultiplier(int p0) { meglerProps.put("ScanMultiplier", Integer.valueOf(p0)); return this; }
            public android.net.wifi.WifiManager.ScreenOffScanSchedule.Builder setStationaryScanInterval(java.time.Duration p0) { meglerProps.put("StationaryScanInterval", p0); return this; }
        }
    }
    public static class ScreenOnScanSchedule {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public ScreenOnScanSchedule(java.time.Duration p0, int p1) {}
        public java.time.Duration getScanInterval() { return (java.time.Duration) meglerProps.get("ScanInterval"); }
        public int getScanType() { return (meglerProps.get("ScanType") instanceof Integer ? (Integer) meglerProps.get("ScanType") : 0); }
        ScreenOnScanSchedule() { this((java.time.Duration) null, (int) 0); }
    }
    public interface SoftApCallback {
        default void onBlockedClientConnecting(android.net.wifi.WifiClient p0, int p1) {}
        default void onCapabilityChanged(android.net.wifi.SoftApCapability p0) {}
        default void onClientsDisconnected(android.net.wifi.SoftApInfo p0, java.util.List p1) {}
        default void onConnectedClientsChanged(android.net.wifi.SoftApInfo p0, java.util.List p1) {}
        default void onConnectedClientsChanged(java.util.List p0) {}
        default void onInfoChanged(android.net.wifi.SoftApInfo p0) {}
        default void onInfoChanged(java.util.List p0) {}
        default void onStateChanged(int p0, int p1) {}
        default void onStateChanged(android.net.wifi.SoftApState p0) {}
    }
    public static abstract class SubsystemRestartTrackingCallback {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public SubsystemRestartTrackingCallback() {}
        public abstract void onSubsystemRestarted();
        public abstract void onSubsystemRestarting();
    }
    public interface SuggestionConnectionStatusListener {
        void onConnectionStatus(android.net.wifi.WifiNetworkSuggestion p0, int p1);
    }
    public interface SuggestionUserApprovalStatusListener {
        void onUserApprovalStatusChange(int p0);
    }
    public interface TrafficStateCallback {
        int DATA_ACTIVITY_IN = 1;
        int DATA_ACTIVITY_INOUT = 3;
        int DATA_ACTIVITY_NONE = 0;
        int DATA_ACTIVITY_OUT = 2;
        void onStateChanged(int p0);
    }
    public interface WifiConnectedNetworkScorer {
        default void onNetworkSwitchAccepted(int p0, int p1, java.lang.String p2) {}
        default void onNetworkSwitchRejected(int p0, int p1, java.lang.String p2) {}
        void onSetScoreUpdateObserver(android.net.wifi.WifiManager.ScoreUpdateObserver p0);
        default void onStart(int p0) {}
        default void onStart(android.net.wifi.WifiConnectedSessionInfo p0) {}
        void onStop(int p0);
    }
    public static class WifiLock {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        /* nothing to hold the radio awake for here: counted, as the platform's, so isHeld answers */
        private int count; private boolean counted = true;
        public synchronized void acquire() { count = counted ? count + 1 : 1; }
        protected void finalize() {}
        public synchronized boolean isHeld() { return count > 0; }
        public synchronized void release() { if (count > 0) count = counted ? count - 1 : 0; else if (counted) throw new RuntimeException("WifiLock under-locked"); }
        public synchronized void setReferenceCounted(boolean p0) { counted = p0; }
        public void setWorkSource(android.os.WorkSource p0) { meglerProps.put("WorkSource", p0); }
        protected WifiLock() {}
    }
    public interface WifiLowLatencyLockListener {
        void onActivatedStateChanged(boolean p0);
        default void onActiveUsersChanged(int[] p0) {}
        default void onOwnershipChanged(int[] p0) {}
    }
    public interface WifiNetworkStateChangedListener {
        int WIFI_NETWORK_STATUS_AUTHENTICATING = 4;
        int WIFI_NETWORK_STATUS_CONNECTED = 6;
        int WIFI_NETWORK_STATUS_CONNECTING = 3;
        int WIFI_NETWORK_STATUS_DISCONNECTED = 7;
        int WIFI_NETWORK_STATUS_FAILED = 8;
        int WIFI_NETWORK_STATUS_IDLE = 1;
        int WIFI_NETWORK_STATUS_OBTAINING_IPADDR = 5;
        int WIFI_NETWORK_STATUS_SCANNING = 2;
        int WIFI_ROLE_CLIENT_PRIMARY = 1;
        int WIFI_ROLE_CLIENT_SECONDARY_INTERNET = 2;
        int WIFI_ROLE_CLIENT_SECONDARY_LOCAL_ONLY = 3;
        void onWifiNetworkStateChanged(int p0, int p1);
    }
    public interface WifiStateChangedListener {
        void onWifiStateChanged();
    }
    public interface WifiVerboseLoggingStatusChangedListener {
        void onWifiVerboseLoggingStatusChanged(boolean p0);
    }
    public static abstract class WpsCallback {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public WpsCallback() {}
        public abstract void onFailed(int p0);
        public abstract void onStarted(java.lang.String p0);
        public abstract void onSucceeded();
    }
}
