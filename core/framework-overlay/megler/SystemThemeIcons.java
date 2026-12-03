package megler;

/** PNGs from the host's active system theme; null when no suitable icon is available. */
public final class SystemThemeIcons {
    public static final String SEARCH = "icon-m-search", ADD = "icon-m-add", CLOSE = "icon-m-close",
            SHARE = "icon-m-share", DELETE = "icon-m-delete", EDIT = "icon-m-edit",
            REFRESH = "icon-m-refresh", CAMERA = "icon-m-camera", SEND = "icon-m-send",
            SAVE = "icon-m-save", MORE = "icon-m-more",
            PLAY = "icon-m-play", PAUSE = "icon-m-pause", NEXT = "icon-m-next",
            PREVIOUS = "icon-m-previous", CALL = "icon-m-call", MAIL = "icon-m-mail",
            UPLOAD = "icon-m-upload", SETTINGS = "icon-m-setting", HISTORY = "icon-m-history",
            IMAGE = "icon-m-image", LOCK = "icon-m-lock", WARNING = "icon-m-warning",
            CROP = "icon-m-crop", ROTATE = "icon-m-rotate", FAST_FORWARD = "icon-m-media-forward",
            REWIND = "icon-m-media-rewind",
            CALENDAR_DAY = "icon-m-calendar-day", CALENDAR_MONTH = "icon-m-calendar-month",
            DOWNLOAD = "icon-m-download", COPY = "icon-m-copy", CUT = "icon-m-cut",
            PASTE = "icon-m-paste", PRINT = "icon-m-print", FILTER = "icon-m-filter",
            SYNC = "icon-m-sync", BACKSPACE = "icon-m-backspace", DIALPAD = "icon-m-dialpad",
            POWER = "icon-m-power", ALARM_CLOCK = "icon-m-alarm-clock", HELP = "icon-m-question",
            INFO = "icon-m-about", MICROPHONE = "icon-m-microphone", SPEAKER_MUTE = "icon-m-speaker-mute",
            SPEAKER_ON = "icon-m-speaker-on", CHAT = "icon-m-chat", VOICEMAIL = "icon-m-voicemail",
            BLUETOOTH = "icon-m-bluetooth", SDCARD = "icon-m-sd-card", HEADSET = "icon-m-headset",
            REMINDER = "icon-m-notifications", INCOMING_CALL = "icon-m-incoming-call",
            OUTGOING_CALL = "icon-m-outgoing-call", MISSED_CALL = "icon-m-missed-call",
            SORT_DESC = "icon-m-sort-desc", SHOW_PASSWORD = "icon-m-show-password",
            HIDE_PASSWORD = "icon-m-hide-password", AIRPLANE_MODE = "icon-m-airplane-mode",
            FLASHLIGHT = "icon-m-flashlight", USB = "icon-m-usb", NFC = "icon-m-nfc",
            SCREENSHOT = "icon-m-screenshot", TIMER = "icon-m-timer", STOPWATCH = "icon-m-stopwatch",
            CALCULATOR = "icon-m-calculator", KEYBOARD = "icon-m-keyboard",
            SELECT_ALL = "icon-m-select-all", NEW_FOLDER = "icon-m-new-folder",
            REBOOT = "icon-m-reboot", REPLY = "icon-m-reply", REPLY_ALL = "icon-m-reply-all",
            FORWARD_MESSAGE = "icon-m-message-forward", BACK = "icon-m-back", ARROW_UP = "icon-m-arrow-up",
            CHEVRON_RIGHT = "icon-m-right-alt", CHEVRON_DOWN = "icon-m-down-alt",
            CHECK = "icon-m-accept", TIME = "icon-m-time", LOCATION = "icon-m-location",
            SHUFFLE = "icon-m-shuffle", REPEAT = "icon-m-repeat",
            HOME = "icon-m-home", FAVORITE = "icon-m-favorite", FAVORITE_SELECTED = "icon-m-favorite-selected",
            BOOKMARK = "icon-m-bookmark", BOOKMARK_ACTIVE = "icon-m-bookmark-active",
            BOOKMARK_NON_ACTIVE = "icon-m-bookmark-non-active", PERSON = "icon-m-person", PEOPLE = "icon-m-people",
            MENU = "icon-m-menu", FOLDER = "icon-m-folder", ATTACH = "icon-m-attach", LINK = "icon-m-link",
            STOP = "icon-m-stop",
            VIDEO = "icon-m-video", MUSIC = "icon-m-music", MICROPHONE_MUTE = "icon-m-mic-mute",
            NOTIFICATIONS_MUTE = "icon-m-notifications-mute", EXPAND = "icon-m-expand",
            COLLAPSE = "icon-m-collapse", SORT_ASC = "icon-m-sort-asc", ARROW_DOWN = "icon-m-arrow-down",
            ARROW_LEFT = "icon-m-arrow", ARROW_RIGHT = "icon-m-right", UP = "icon-m-up", DOWN = "icon-m-down",
            LEFT = "icon-m-left", RIGHT = "icon-m-right", ERROR = "icon-m-error", PIN = "icon-m-pin",
            QR = "icon-m-qr", CLOUD_DOWNLOAD = "icon-m-cloud-download", CLOUD_UPLOAD = "icon-m-cloud-upload",
            REPEAT_SINGLE = "icon-m-repeat-single";

    private SystemThemeIcons() {}

    public static native byte[] read(String iconName);
}
