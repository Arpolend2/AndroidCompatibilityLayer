package android.content.res;

import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.graphics.PorterDuffColorFilter;
import android.graphics.Rect;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.VectorDrawable;
import android.util.TypedValue;
import megler.SystemThemeIcons;
import org.xmlpull.v1.XmlPullParser;
import org.xmlpull.v1.XmlPullParserException;

public final class AuroraThemeIcons {
    private static boolean sUnavailableLogged, sDrawnLogged;
    private static final Recognizer RECOGNIZER = new Recognizer();

    private AuroraThemeIcons() {}

    public static boolean isSystemIcon(Drawable drawable) {
        if (drawable instanceof IconBitmap) {
            IconBitmap icon = (IconBitmap) drawable;
            return icon.getBitmap() == icon.systemBitmap && !icon.systemBitmap.isRecycled();
        }
        return drawable instanceof IconVector && !((IconVector) drawable).bitmap.isRecycled();
    }

    public static String systemIconName(Drawable drawable) {
        if (!isSystemIcon(drawable)) return null;
        if (drawable instanceof IconBitmap) return ((IconBitmap) drawable).iconName;
        return ((IconVector) drawable).iconName;
    }

    interface Source { Bitmap load(String iconName); }

    private static final Source SYSTEM = new Source() {
        @Override public Bitmap load(String iconName) {
            byte[] bytes = SystemThemeIcons.read(iconName);
            return bytes == null ? null : BitmapFactory.decodeByteArray(bytes, 0, bytes.length);
        }
    };

    static String iconFor(int id, String name) {
        switch (id) {
        case android.R.drawable.ic_menu_search: return SystemThemeIcons.SEARCH;
        case android.R.drawable.ic_menu_add:
        case android.R.drawable.ic_input_add: return SystemThemeIcons.ADD;
        case android.R.drawable.ic_delete:
        case android.R.drawable.ic_notification_clear_all:
        case android.R.drawable.ic_menu_delete: return SystemThemeIcons.DELETE;
        case android.R.drawable.ic_menu_close_clear_cancel: return SystemThemeIcons.CLOSE;
        case android.R.drawable.ic_menu_share: return SystemThemeIcons.SHARE;
        case android.R.drawable.ic_menu_edit: return SystemThemeIcons.EDIT;
        case android.R.drawable.ic_menu_camera: return SystemThemeIcons.CAMERA;
        case android.R.drawable.ic_menu_send: return SystemThemeIcons.SEND;
        case android.R.drawable.ic_menu_save: return SystemThemeIcons.SAVE;
        case android.R.drawable.ic_menu_more: return SystemThemeIcons.MORE;
        case android.R.drawable.ic_media_play: return SystemThemeIcons.PLAY;
        case android.R.drawable.ic_media_pause: return SystemThemeIcons.PAUSE;
        case android.R.drawable.ic_media_next: return SystemThemeIcons.NEXT;
        case android.R.drawable.ic_media_previous: return SystemThemeIcons.PREVIOUS;
        case android.R.drawable.ic_menu_call: return SystemThemeIcons.CALL;
        case android.R.drawable.ic_dialog_email: return SystemThemeIcons.MAIL;
        case android.R.drawable.ic_menu_upload: return SystemThemeIcons.UPLOAD;
        case android.R.drawable.ic_menu_preferences: return SystemThemeIcons.SETTINGS;
        case android.R.drawable.ic_menu_manage: return SystemThemeIcons.SETTINGS;
        case android.R.drawable.ic_menu_recent_history: return SystemThemeIcons.HISTORY;
        case android.R.drawable.ic_menu_gallery: return SystemThemeIcons.IMAGE;
        case android.R.drawable.ic_lock_lock:
        case android.R.drawable.ic_partial_secure:
        case android.R.drawable.ic_secure:
        case android.R.drawable.ic_lock_idle_lock: return SystemThemeIcons.LOCK;
        case android.R.drawable.ic_dialog_alert: return SystemThemeIcons.WARNING;
        case android.R.drawable.ic_popup_disk_full: return SystemThemeIcons.WARNING;
        case android.R.drawable.ic_menu_crop: return SystemThemeIcons.CROP;
        case android.R.drawable.ic_menu_rotate: return SystemThemeIcons.ROTATE;
        case android.R.drawable.ic_media_ff: return SystemThemeIcons.FAST_FORWARD;
        case android.R.drawable.ic_media_rew: return SystemThemeIcons.REWIND;
        case android.R.drawable.ic_menu_agenda:
        case android.R.drawable.ic_menu_my_calendar:
        case android.R.drawable.ic_menu_week: return SystemThemeIcons.CALENDAR_MONTH;
        case android.R.drawable.ic_menu_day: return SystemThemeIcons.CALENDAR_DAY;
        case android.R.drawable.ic_menu_today: return SystemThemeIcons.CALENDAR_DAY;
        case android.R.drawable.ic_menu_month: return SystemThemeIcons.CALENDAR_MONTH;
        case android.R.drawable.ic_menu_zoom: return SystemThemeIcons.SEARCH;
        case android.R.drawable.ic_menu_upload_you_tube: return SystemThemeIcons.UPLOAD;
        case android.R.drawable.ic_popup_sync:
        case android.R.drawable.stat_notify_sync_noanim: return SystemThemeIcons.SYNC;
        case android.R.drawable.ic_input_delete: return SystemThemeIcons.BACKSPACE;
        case android.R.drawable.stat_notify_more: return SystemThemeIcons.MORE;
        case android.R.drawable.stat_sys_download: return SystemThemeIcons.DOWNLOAD;
        case android.R.drawable.stat_sys_upload: return SystemThemeIcons.UPLOAD;
        case android.R.drawable.stat_sys_speakerphone: return SystemThemeIcons.SPEAKER_ON;
        case android.R.drawable.ic_dialog_dialer: return SystemThemeIcons.DIALPAD;
        case android.R.drawable.ic_lock_power_off: return SystemThemeIcons.POWER;
        case android.R.drawable.ic_lock_idle_alarm: return SystemThemeIcons.ALARM_CLOCK;
        case android.R.drawable.ic_menu_help: return SystemThemeIcons.HELP;
        case android.R.drawable.ic_menu_info_details:
        case android.R.drawable.ic_dialog_info: return SystemThemeIcons.INFO;
        case android.R.drawable.ic_btn_speak_now: return SystemThemeIcons.MICROPHONE;
        case android.R.drawable.ic_lock_silent_mode: return SystemThemeIcons.SPEAKER_MUTE;
        case android.R.drawable.ic_lock_silent_mode_off: return SystemThemeIcons.SPEAKER_ON;
        case android.R.drawable.sym_action_email: return SystemThemeIcons.MAIL;
        case android.R.drawable.sym_action_chat: return SystemThemeIcons.CHAT;
        case android.R.drawable.stat_notify_voicemail: return SystemThemeIcons.VOICEMAIL;
        case android.R.drawable.stat_sys_data_bluetooth: return SystemThemeIcons.BLUETOOTH;
        case android.R.drawable.stat_notify_chat: return SystemThemeIcons.CHAT;
        case android.R.drawable.stat_notify_error:
        case android.R.drawable.stat_sys_warning: return SystemThemeIcons.WARNING;
        case android.R.drawable.stat_sys_phone_call: return SystemThemeIcons.CALL;
        case android.R.drawable.stat_notify_sdcard: return SystemThemeIcons.SDCARD;
        case android.R.drawable.stat_sys_headset: return SystemThemeIcons.HEADSET;
        case android.R.drawable.ic_popup_reminder: return SystemThemeIcons.REMINDER;
        case android.R.drawable.sym_action_call: return SystemThemeIcons.CALL;
        case android.R.drawable.sym_call_incoming: return SystemThemeIcons.INCOMING_CALL;
        case android.R.drawable.sym_call_outgoing: return SystemThemeIcons.OUTGOING_CALL;
        case android.R.drawable.sym_call_missed:
        case android.R.drawable.stat_notify_missed_call: return SystemThemeIcons.MISSED_CALL;
        case android.R.drawable.ic_menu_sort_by_size: return SystemThemeIcons.SORT_DESC;
        case android.R.drawable.ic_search_category_default: return SystemThemeIcons.SEARCH;
        case android.R.drawable.ic_info: return SystemThemeIcons.INFO;
        case android.R.drawable.ic_safety_protection: return SystemThemeIcons.LOCK;
        case android.R.drawable.stat_notify_sync: return SystemThemeIcons.SYNC;
        case android.R.drawable.stat_sys_download_done: return SystemThemeIcons.DOWNLOAD;
        case android.R.drawable.stat_sys_upload_done: return SystemThemeIcons.UPLOAD;
        case android.R.drawable.ic_menu_mylocation:
        case android.R.drawable.ic_menu_myplaces:
        case android.R.drawable.ic_menu_directions:
        case android.R.drawable.ic_dialog_map: return SystemThemeIcons.LOCATION;
        case android.R.drawable.ic_menu_sort_alphabetically: return SystemThemeIcons.SORT_ASC;
        case android.R.drawable.stat_notify_call_mute: return SystemThemeIcons.MICROPHONE_MUTE;
        case android.R.drawable.sym_contact_card: return SystemThemeIcons.PERSON;
        case android.R.drawable.stat_notify_sdcard_prepare: return SystemThemeIcons.SDCARD;
        case android.R.drawable.stat_notify_sdcard_usb: return SystemThemeIcons.USB;
        }
        if (name == null) return null;
        if ((id >>> 24) == 1) {
            switch (name) {
            case "ic_menu_copy": return SystemThemeIcons.COPY;
            case "ic_menu_cut": return SystemThemeIcons.CUT;
            case "ic_menu_paste": return SystemThemeIcons.PASTE;
            case "ic_menu_share_material": return SystemThemeIcons.SHARE;
            case "ic_menu_search_material": return SystemThemeIcons.SEARCH;
            case "ic_menu_find_material":
            case "ic_search_api_material": return SystemThemeIcons.SEARCH;
            case "ic_voice_search_api_material": return SystemThemeIcons.MICROPHONE;
            case "ic_clear_material": return SystemThemeIcons.CLOSE;
            case "ic_dialog_alert_material": return SystemThemeIcons.WARNING;
            case "ic_camera": return SystemThemeIcons.CAMERA;
            case "ic_info_outline":
            case "ic_info_outline_24": return SystemThemeIcons.INFO;
            case "ic_menu_refresh":
            case "ic_refresh": return SystemThemeIcons.REFRESH;
            case "ic_mic": return SystemThemeIcons.MICROPHONE;
            case "ic_print": return SystemThemeIcons.PRINT;
            case "ic_screenshot": return SystemThemeIcons.SCREENSHOT;
            case "ic_sd_card_48dp": return SystemThemeIcons.SDCARD;
            case "ic_settings_24dp": return SystemThemeIcons.SETTINGS;
            case "ic_usb_48dp": return SystemThemeIcons.USB;
            case "ic_close": return SystemThemeIcons.CLOSE;
            case "ic_ab_back_material": return SystemThemeIcons.BACK;
            case "ic_menu_moreoverflow_material":
            case "ic_menu_moreoverflow_material_dark":
            case "ic_menu_moreoverflow_material_light": return SystemThemeIcons.MORE;
            default: break;
            }
            return null;
        }
        switch (name) {
        case "ic_search": case "ic_action_search": return SystemThemeIcons.SEARCH;
        case "ic_add": case "ic_action_add": return SystemThemeIcons.ADD;
        case "ic_close": case "ic_action_close": return SystemThemeIcons.CLOSE;
        case "ic_share": case "ic_action_share": return SystemThemeIcons.SHARE;
        case "ic_delete": case "ic_action_delete": return SystemThemeIcons.DELETE;
        case "ic_edit": case "ic_action_edit": return SystemThemeIcons.EDIT;
        case "ic_refresh": case "ic_action_refresh": return SystemThemeIcons.REFRESH;
        case "ic_camera": case "ic_action_camera": return SystemThemeIcons.CAMERA;
        case "ic_send": case "ic_action_send": return SystemThemeIcons.SEND;
        case "ic_save": case "ic_action_save": return SystemThemeIcons.SAVE;
        case "ic_more": case "ic_action_more": return SystemThemeIcons.MORE;
        case "ic_action_play": case "ic_media_play": return SystemThemeIcons.PLAY;
        case "ic_action_pause": case "ic_media_pause": return SystemThemeIcons.PAUSE;
        case "ic_action_next": case "ic_media_next": return SystemThemeIcons.NEXT;
        case "ic_action_previous": case "ic_media_previous": return SystemThemeIcons.PREVIOUS;
        case "ic_action_shuffle": case "ic_media_shuffle": case "ic_shuffle": return SystemThemeIcons.SHUFFLE;
        case "ic_action_repeat": case "ic_media_repeat": case "ic_repeat": return SystemThemeIcons.REPEAT;
        case "ic_action_call": return SystemThemeIcons.CALL;
        case "ic_action_email": return SystemThemeIcons.MAIL;
        case "ic_action_upload": return SystemThemeIcons.UPLOAD;
        case "ic_settings": case "ic_action_settings": return SystemThemeIcons.SETTINGS;
        case "ic_action_history": return SystemThemeIcons.HISTORY;
        case "ic_action_gallery": return SystemThemeIcons.IMAGE;
        case "ic_action_lock": return SystemThemeIcons.LOCK;
        case "ic_action_warning": return SystemThemeIcons.WARNING;
        case "ic_action_crop": return SystemThemeIcons.CROP;
        case "ic_action_rotate": return SystemThemeIcons.ROTATE;
        case "ic_action_fast_forward": case "ic_media_ff": return SystemThemeIcons.FAST_FORWARD;
        case "ic_action_rewind": case "ic_media_rew": return SystemThemeIcons.REWIND;
        case "ic_action_calendar_day": return SystemThemeIcons.CALENDAR_DAY;
        case "ic_action_calendar_month": return SystemThemeIcons.CALENDAR_MONTH;
        case "ic_action_download": return SystemThemeIcons.DOWNLOAD;
        case "ic_action_copy": return SystemThemeIcons.COPY;
        case "ic_action_cut": return SystemThemeIcons.CUT;
        case "ic_action_paste": return SystemThemeIcons.PASTE;
        case "ic_action_print": return SystemThemeIcons.PRINT;
        case "ic_action_filter": return SystemThemeIcons.FILTER;
        case "ic_action_sync": return SystemThemeIcons.SYNC;
        case "ic_action_backspace": return SystemThemeIcons.BACKSPACE;
        case "ic_action_dialpad": return SystemThemeIcons.DIALPAD;
        case "ic_action_alarm_clock": return SystemThemeIcons.ALARM_CLOCK;
        case "ic_action_microphone": return SystemThemeIcons.MICROPHONE;
        case "ic_action_incoming_call": return SystemThemeIcons.INCOMING_CALL;
        case "ic_action_outgoing_call": return SystemThemeIcons.OUTGOING_CALL;
        case "ic_action_missed_call": return SystemThemeIcons.MISSED_CALL;
        case "ic_action_bluetooth": return SystemThemeIcons.BLUETOOTH;
        case "ic_action_voicemail": return SystemThemeIcons.VOICEMAIL;
        case "ic_action_headset": return SystemThemeIcons.HEADSET;
        case "ic_action_speaker_mute": return SystemThemeIcons.SPEAKER_MUTE;
        case "ic_action_speaker_on": return SystemThemeIcons.SPEAKER_ON;
        case "ic_action_help": return SystemThemeIcons.HELP;
        case "ic_action_info": return SystemThemeIcons.INFO;
        case "ic_action_chat": return SystemThemeIcons.CHAT;
        case "ic_action_power_off": return SystemThemeIcons.POWER;
        case "ic_action_sd_card": return SystemThemeIcons.SDCARD;
        case "ic_action_show_password": return SystemThemeIcons.SHOW_PASSWORD;
        case "ic_action_hide_password": return SystemThemeIcons.HIDE_PASSWORD;
        case "ic_action_airplane_mode": return SystemThemeIcons.AIRPLANE_MODE;
        case "ic_action_flashlight": return SystemThemeIcons.FLASHLIGHT;
        case "ic_action_usb": return SystemThemeIcons.USB;
        case "ic_action_nfc": return SystemThemeIcons.NFC;
        case "ic_action_screenshot": return SystemThemeIcons.SCREENSHOT;
        case "ic_action_timer": return SystemThemeIcons.TIMER;
        case "ic_action_stopwatch": return SystemThemeIcons.STOPWATCH;
        case "ic_action_calculator": return SystemThemeIcons.CALCULATOR;
        case "ic_action_keyboard": return SystemThemeIcons.KEYBOARD;
        case "ic_action_select_all": return SystemThemeIcons.SELECT_ALL;
        case "ic_action_new_folder": return SystemThemeIcons.NEW_FOLDER;
        case "ic_action_reboot": return SystemThemeIcons.REBOOT;
        case "ic_action_reply": return SystemThemeIcons.REPLY;
        case "ic_action_reply_all": return SystemThemeIcons.REPLY_ALL;
        case "ic_action_forward_message": return SystemThemeIcons.FORWARD_MESSAGE;
        default: return normalizedIconFor(normalizeName(name));
        }
    }

    private static String normalizeName(String name) {
        String normalized = name;
        String[] prefixes = {"baseline_", "outline_", "round_", "sharp_", "twotone_", "abc_ic_ab_", "ic_action_",
                "ic_media_", "mtrl_ic_", "design_ic_", "material_ic_", "ic_"};
        String[] suffixes = {"_mtrl_am_alpha", "_mtrl_alpha", "_material", "_24dp", "_24",
                "_black", "_white", "_dark", "_light", "_color"};
        boolean changed;
        do {
            changed = false;
            for (String prefix : prefixes) {
                if (normalized.startsWith(prefix)) {
                    normalized = normalized.substring(prefix.length());
                    changed = true;
                    break;
                }
            }
        } while (changed);
        do {
            changed = false;
            for (String suffix : suffixes) {
                if (normalized.endsWith(suffix)) {
                    normalized = normalized.substring(0, normalized.length() - suffix.length());
                    changed = true;
                    break;
                }
            }
        } while (changed);
        return normalized;
    }

    private static String normalizedIconFor(String name) {
        switch (name) {
        case "search": case "search_api":
        case "menu_search": case "menu_zoom": case "find": return SystemThemeIcons.SEARCH;
        case "add": case "menu_add": case "plus": case "create": return SystemThemeIcons.ADD;
        case "close": case "clear": case "cancel": case "close_clear_cancel":
        case "menu_close_clear_cancel": case "xmark": return SystemThemeIcons.CLOSE;
        case "share": case "menu_share": return SystemThemeIcons.SHARE;
        case "delete": case "menu_delete": case "trash": case "remove": return SystemThemeIcons.DELETE;
        case "edit": case "menu_edit": case "pencil": return SystemThemeIcons.EDIT;
        case "refresh": case "menu_refresh": case "reload": return SystemThemeIcons.REFRESH;
        case "camera": case "menu_camera": return SystemThemeIcons.CAMERA;
        case "send": case "menu_send": return SystemThemeIcons.SEND;
        case "save": case "menu_save": return SystemThemeIcons.SAVE;
        case "more": case "moreoverflow": case "menu_more": case "menu_overflow":
        case "menu_moreoverflow": case "overflow": case "more_options": case "more_vert": case "more_horiz":
        case "overflow_vertical": case "overflow_horizontal":
            return SystemThemeIcons.MORE;
        case "play": return SystemThemeIcons.PLAY;
        case "pause": return SystemThemeIcons.PAUSE;
        case "next": case "next_song": return SystemThemeIcons.NEXT;
        case "previous": case "prev": case "previous_song": return SystemThemeIcons.PREVIOUS;
        case "call": case "menu_call": case "phone": return SystemThemeIcons.CALL;
        case "email": case "mail": return SystemThemeIcons.MAIL;
        case "upload": case "menu_upload": return SystemThemeIcons.UPLOAD;
        case "setting": case "settings": case "gear": case "menu_settings": case "preferences":
        case "manage": case "menu_manage": return SystemThemeIcons.SETTINGS;
        case "history": case "recent_history": return SystemThemeIcons.HISTORY;
        case "gallery": case "menu_gallery": case "image": case "photo": return SystemThemeIcons.IMAGE;
        case "lock": case "secure": return SystemThemeIcons.LOCK;
        case "warning": case "alert": case "dialog_alert": return SystemThemeIcons.WARNING;
        case "error": return SystemThemeIcons.ERROR;
        case "crop": return SystemThemeIcons.CROP;
        case "rotate": return SystemThemeIcons.ROTATE;
        case "fast_forward": case "ff": case "media_forward": return SystemThemeIcons.FAST_FORWARD;
        case "rewind": case "media_rewind": case "rew": return SystemThemeIcons.REWIND;
        case "calendar_day": case "day": case "today": return SystemThemeIcons.CALENDAR_DAY;
        case "calendar_month": case "agenda": case "week": case "month": return SystemThemeIcons.CALENDAR_MONTH;
        case "download": case "menu_download": return SystemThemeIcons.DOWNLOAD;
        case "copy": case "menu_copy": return SystemThemeIcons.COPY;
        case "cut": case "menu_cut": return SystemThemeIcons.CUT;
        case "paste": case "menu_paste": return SystemThemeIcons.PASTE;
        case "print": return SystemThemeIcons.PRINT;
        case "filter": return SystemThemeIcons.FILTER;
        case "sync": return SystemThemeIcons.SYNC;
        case "backspace": case "keyboard_backspace": case "input_delete": return SystemThemeIcons.BACKSPACE;
        case "dialpad": case "dialer": return SystemThemeIcons.DIALPAD;
        case "power": case "power_off": return SystemThemeIcons.POWER;
        case "alarm": case "alarm_clock": return SystemThemeIcons.ALARM_CLOCK;
        case "help": case "menu_help": case "question": return SystemThemeIcons.HELP;
        case "about": case "info": case "menu_info": case "info_outline": return SystemThemeIcons.INFO;
        case "mic": case "microphone": case "voice_search": return SystemThemeIcons.MICROPHONE;
        case "speaker_mute": case "volume_mute": return SystemThemeIcons.SPEAKER_MUTE;
        case "speaker_on": case "volume_on": return SystemThemeIcons.SPEAKER_ON;
        case "mic_mute": case "microphone_mute": return SystemThemeIcons.MICROPHONE_MUTE;
        case "chat": case "comment": case "message": return SystemThemeIcons.CHAT;
        case "voicemail": return SystemThemeIcons.VOICEMAIL;
        case "bluetooth": return SystemThemeIcons.BLUETOOTH;
        case "sd_card": case "storage": return SystemThemeIcons.SDCARD;
        case "headset": case "headphone": return SystemThemeIcons.HEADSET;
        case "reminder": case "notifications": case "bell": return SystemThemeIcons.REMINDER;
        case "notifications_mute": return SystemThemeIcons.NOTIFICATIONS_MUTE;
        case "incoming_call": return SystemThemeIcons.INCOMING_CALL;
        case "outgoing_call": return SystemThemeIcons.OUTGOING_CALL;
        case "missed_call": return SystemThemeIcons.MISSED_CALL;
        case "sort_desc": case "sort_by_size": return SystemThemeIcons.SORT_DESC;
        case "sort_asc": return SystemThemeIcons.SORT_ASC;
        case "show_password": case "visibility": return SystemThemeIcons.SHOW_PASSWORD;
        case "hide_password": case "visibility_off": return SystemThemeIcons.HIDE_PASSWORD;
        case "airplane_mode": return SystemThemeIcons.AIRPLANE_MODE;
        case "flashlight": return SystemThemeIcons.FLASHLIGHT;
        case "usb": return SystemThemeIcons.USB;
        case "nfc": return SystemThemeIcons.NFC;
        case "screenshot": return SystemThemeIcons.SCREENSHOT;
        case "timer": return SystemThemeIcons.TIMER;
        case "stopwatch": return SystemThemeIcons.STOPWATCH;
        case "calculator": return SystemThemeIcons.CALCULATOR;
        case "keyboard": return SystemThemeIcons.KEYBOARD;
        case "select_all": return SystemThemeIcons.SELECT_ALL;
        case "new_folder": case "create_folder": return SystemThemeIcons.NEW_FOLDER;
        case "reboot": return SystemThemeIcons.REBOOT;
        case "reply": return SystemThemeIcons.REPLY;
        case "reply_all": return SystemThemeIcons.REPLY_ALL;
        case "forward_message": case "message_forward": return SystemThemeIcons.FORWARD_MESSAGE;
        case "back": case "arrow_back": case "ab_back": case "navigate_back": return SystemThemeIcons.BACK;
        case "arrow_up": case "up": return SystemThemeIcons.ARROW_UP;
        case "arrow_down": case "down": return SystemThemeIcons.ARROW_DOWN;
        case "arrow_left": case "chevron_left": case "left": return SystemThemeIcons.ARROW_LEFT;
        case "arrow_right": case "chevron_right": case "right": return SystemThemeIcons.ARROW_RIGHT;
        case "chevron_down": case "arrow_drop_down": return SystemThemeIcons.CHEVRON_DOWN;
        case "check": case "done": case "accept": return SystemThemeIcons.CHECK;
        case "time": case "clock": return SystemThemeIcons.TIME;
        case "location": case "place": return SystemThemeIcons.LOCATION;
        case "shuffle": return SystemThemeIcons.SHUFFLE;
        case "repeat": case "loop": return SystemThemeIcons.REPEAT;
        case "repeat_single": case "repeat_one": return SystemThemeIcons.REPEAT_SINGLE;
        case "home": case "menu_home": return SystemThemeIcons.HOME;
        case "menu": case "navigation_menu": return SystemThemeIcons.MENU;
        case "favorite": return SystemThemeIcons.FAVORITE;
        case "favorite_selected": case "favorite_active": return SystemThemeIcons.FAVORITE_SELECTED;
        case "bookmark": return SystemThemeIcons.BOOKMARK;
        case "bookmark_active": return SystemThemeIcons.BOOKMARK_ACTIVE;
        case "bookmark_non_active": return SystemThemeIcons.BOOKMARK_NON_ACTIVE;
        case "person": case "account": case "profile": return SystemThemeIcons.PERSON;
        case "people": case "contacts": return SystemThemeIcons.PEOPLE;
        case "folder": return SystemThemeIcons.FOLDER;
        case "attach": case "attachment": return SystemThemeIcons.ATTACH;
        case "link": return SystemThemeIcons.LINK;
        case "stop": return SystemThemeIcons.STOP;
        case "video": return SystemThemeIcons.VIDEO;
        case "music": case "audio": return SystemThemeIcons.MUSIC;
        case "expand": return SystemThemeIcons.EXPAND;
        case "collapse": return SystemThemeIcons.COLLAPSE;
        case "pin": case "place_pin": return SystemThemeIcons.PIN;
        case "qr": case "qr_code": return SystemThemeIcons.QR;
        case "cloud_download": return SystemThemeIcons.CLOUD_DOWNLOAD;
        case "cloud_upload": return SystemThemeIcons.CLOUD_UPLOAD;
        case "abc_ic_ab_back_material": return SystemThemeIcons.BACK;
        default: return null;
        }
    }

    private static boolean isWhiteVariant(String name) {
        String normalized = name;
        String[] suffixes = {"_mtrl_am_alpha", "_mtrl_alpha", "_material", "_24dp", "_24"};
        boolean changed;
        do {
            changed = false;
            for (String suffix : suffixes) {
                if (normalized.endsWith(suffix)) {
                    normalized = normalized.substring(0, normalized.length() - suffix.length());
                    changed = true;
                    break;
                }
            }
        } while (changed);
        return normalized.endsWith("_white");
    }

    static Drawable replace(Resources resources, int id, Drawable original) {
        if (!megler.NativeUi.enabled()) return original;
        return replace(resources, id, original, SYSTEM);
    }

    static Drawable replace(Resources resources, int id, Drawable original, Source source) {
        return replace(resources, id, original, source, RECOGNIZER);
    }

    static Drawable replace(Resources resources, int id, Drawable original, Source source, Recognizer recognizer) {
        if (id == 0 || original == null ||
                (original.getClass() != BitmapDrawable.class && original.getClass() != VectorDrawable.class) ||
                original.getIntrinsicWidth() <= 0 || original.getIntrinsicHeight() <= 0)
            return original;
        if (original instanceof BitmapDrawable) {
            BitmapDrawable bitmap = (BitmapDrawable) original;
            if (bitmap.getTileModeX() != null || bitmap.getTileModeY() != null ||
                    bitmap.getGravity() != android.view.Gravity.FILL) return original;
        }
        if ((id >>> 24) == 1 && !resources.meglerCanClassifyPlatformDefaults()) return original;
        String icon = iconFor(id, null);
        String name = null;
        boolean verifiedVector = false;
        boolean whiteFill = false;
        if (icon == null) {
            try { name = resources.getResourceEntryName(id); }
            catch (Resources.NotFoundException e) { return original; }
            icon = iconFor(id, name);
            whiteFill = icon != null && isWhiteVariant(name);
            if (icon == null && (id >>> 24) == 0x7f && original.getClass() == VectorDrawable.class) {
                VectorSpec spec = appCompatIcon(resources, id, name);
                if (spec != null) {
                    icon = spec.icon;
                    verifiedVector = true;
                    whiteFill = !spec.themed;
                }
            }
        }
        if (isIconSized(original) && (icon == null
                || (!verifiedVector && (original.isAutoMirrored() || original.isStateful())))) {
            VectorDrawable vector = original instanceof VectorDrawable ? (VectorDrawable) original : null;
            String path = vector == null ? null : vector.meglerIconPathData();
            if (path != null || (icon == null && !original.isAutoMirrored() && !original.isStateful())) {
                // Only immutable metadata reaches the worker; it never touches a Resources or Drawable.
                String candidateName = (id >>> 24) == 1 || icon != null ? null : name;
                Recognizer.Match match = recognizer.lookup(candidateName, path);
                if (match != null && (icon == null || icon.equals(match.icon))) {
                    icon = match.icon;
                    verifiedVector = path != null;
                    whiteFill = verifiedVector ? vector.meglerIconWhiteFill() : match.white;
                }
            }
        }
        if (icon == null) {
            recordUnmapped(resources, id, name, original, "unmapped");
            return original;
        }
        if (original.isAutoMirrored() && !verifiedVector) {
            recordUnmapped(resources, id, name, original, "mirrored");
            return original;
        }
        if (original.isStateful() && (!verifiedVector
                || original.meglerTintList() == null || !original.meglerTintList().isStateful()
                || ((VectorDrawable) original).meglerHasStatefulPaths())) {
            recordUnmapped(resources, id, name, original, "stateful");
            return original;
        }
        Bitmap bitmap = source.load(icon);
        if (bitmap == null) {
            reportUnavailable();
            return original;
        }
        return original instanceof BitmapDrawable
                ? new IconBitmap((BitmapDrawable) original, bitmap, whiteFill, icon)
                : new IconVector((VectorDrawable) original, bitmap, whiteFill, icon);
    }

    private static final class VectorSpec {
        final String name, icon, pathHash;
        final boolean themed, mirrored;
        VectorSpec(String name, String icon, String pathHash, boolean themed, boolean mirrored) {
            this.name = name;
            this.icon = icon;
            this.pathHash = pathHash;
            this.themed = themed;
            this.mirrored = mirrored;
        }
    }

    private static final VectorSpec[] VECTOR_SPECS = {
        new VectorSpec("abc_ic_menu_copy_mtrl_am_alpha", SystemThemeIcons.COPY,
                "5f90d0c6eac4f26a9bce6a3ad44728fdf2719930621fe131ca3a90a8d56a17fc", false, true),
        new VectorSpec("abc_ic_menu_cut_mtrl_alpha", SystemThemeIcons.CUT,
                "095bfccc58a73dbb95667e28b8f51607adbb27b8a03976d1b74d9d8d60dc155f", false, true),
        new VectorSpec("abc_ic_clear_material", SystemThemeIcons.CLOSE,
                "7601535b287eb0a42761215641210833f6e61461ec55a662c160f929bf3eedfc", true, false),
        new VectorSpec("abc_ic_menu_overflow_material", SystemThemeIcons.MORE,
                "ba1a40cb04c96f02b47401910732bac3cc08b31cf417778559c688b9b2322466", true, false),
        new VectorSpec("abc_ic_search_api_material", SystemThemeIcons.SEARCH,
                "b61cf88348046a1b6428315894013986327ccb7f4df3a4d0b7441561b0cfa708", true, false),
        new VectorSpec("abc_ic_voice_search_api_material", SystemThemeIcons.MICROPHONE,
                "bd5638c4968b1df110571c8fe18487ff5d164497bacb0d2c2a9e57715f85115d", true, false),
        new VectorSpec("abc_ic_menu_paste_mtrl_am_alpha", SystemThemeIcons.PASTE,
                "7ab5378c365be78d72f13db76e2a588845030e2ff9da42261167cb2df1b78283", false, false),
        new VectorSpec("abc_ic_menu_selectall_mtrl_alpha", SystemThemeIcons.SELECT_ALL,
                "5f2c7096a895a53e18cdb3034aa566d11e59b0f5c4191012c02651c031e774b6", false, false),
        new VectorSpec("abc_ic_menu_share_mtrl_alpha", SystemThemeIcons.SHARE,
                "b05cc152b6f49b9c5a1ea9a0287af27614ede3a86204dd88b37aca34974cca7e", false, false)
    };

    private static VectorSpec appCompatIcon(Resources resources, int id, String name) {
        VectorSpec spec = null;
        for (VectorSpec candidate : VECTOR_SPECS) {
            if (candidate.name.equals(name)) { spec = candidate; break; }
        }
        if (spec == null) return null;
        if (!resources.meglerCanClassifyPlatformDefaults()) return null;
        TypedValue value = new TypedValue();
        if (!resources.meglerValue(id, value, true) || value.resourceId != id
                || value.type != TypedValue.TYPE_STRING || value.string == null
                || !value.string.toString().endsWith(".xml")) return null;
        ResourcesImpl impl = resources.getImpl();
        if (impl.mDrawableCache.get(id) != null) return null;
        android.util.LongSparseArray<Drawable.ConstantState>[] preloaded = ResourcesImpl.sPreloadedDrawables;
        int dir = impl.mConfiguration.getLayoutDirection();
        if (preloaded != null && dir >= 0 && dir < preloaded.length && preloaded[dir] != null
                && preloaded[dir].get((((long) value.assetCookie) << 32) | value.data) != null) return null;
        try {
            XmlBlock.Parser parser = new XmlBlock(resources.meglerFile(value.string.toString(), id), value.string.toString()).newParser();
            return matchesAppCompatVector(resources, parser, id >>> 24, spec.pathHash, spec.themed, spec.mirrored) ? spec : null;
        } catch (Resources.NotFoundException | XmlPullParserException e) {
            android.util.Log.w("AuroraStyle", "ACL aurora-style: cannot inspect AppCompat vector", e);
            return null;
        }
    }

    static boolean matchesAppCompatVector(Resources resources, XmlBlock.Parser parser, int packageId, String expectedHash,
            boolean themed)
            throws XmlPullParserException {
        return matchesAppCompatVector(resources, parser, packageId, expectedHash, themed, false);
    }

    static boolean matchesAppCompatVector(Resources resources, XmlBlock.Parser parser, int packageId, String expectedHash,
            boolean themed, boolean autoMirrored)
            throws XmlPullParserException {
        if (parser.next() != XmlPullParser.START_TAG || !"vector".equals(parser.getName())
                || parser.getAttributeCount() != (themed ? 5 : 4) + (autoMirrored ? 1 : 0)) return false;
        int found = 0;
        for (int i = 0; i < parser.getAttributeCount(); i++) {
            int attr = parser.getAttributeNameResource(i), type = parser.getAttributeDataType(i), data = parser.getAttributeData(i);
            if (attr == android.R.attr.width && type == TypedValue.TYPE_DIMENSION && data == 0x1801) found |= 1;
            else if (attr == android.R.attr.height && type == TypedValue.TYPE_DIMENSION && data == 0x1801) found |= 2;
            else if (attr == android.R.attr.viewportWidth && type == TypedValue.TYPE_FLOAT && data == Float.floatToIntBits(24f)) found |= 4;
            else if (attr == android.R.attr.viewportHeight && type == TypedValue.TYPE_FLOAT && data == Float.floatToIntBits(24f)) found |= 8;
            else if (themed && attr == android.R.attr.tint && type == TypedValue.TYPE_ATTRIBUTE && (data >>> 24) == packageId
                    && "attr".equals(resources.getResourceTypeName(data))
                    && "colorControlNormal".equals(resources.getResourceEntryName(data))) found |= 16;
            else if (autoMirrored && attr == android.R.attr.autoMirrored
                    && type == TypedValue.TYPE_INT_BOOLEAN && data != 0) found |= 32;
            else return false;
        }
        if (found != ((themed ? 31 : 15) | (autoMirrored ? 32 : 0))
                || parser.next() != XmlPullParser.START_TAG || !"path".equals(parser.getName())
                || parser.getAttributeCount() != 2) return false;
        found = 0;
        for (int i = 0; i < parser.getAttributeCount(); i++) {
            int attr = parser.getAttributeNameResource(i), type = parser.getAttributeDataType(i), data = parser.getAttributeData(i);
            if (attr == android.R.attr.fillColor && (themed
                    ? type == TypedValue.TYPE_REFERENCE && data == android.R.color.white
                    : type == TypedValue.TYPE_INT_COLOR_RGB8 && data == 0xffffffff)) found |= 1;
            else if (attr == android.R.attr.pathData && type == TypedValue.TYPE_STRING
                    && expectedHash.equals(sha256(parser.getAttributeValue(i)))) found |= 2;
            else return false;
        }
        return found == 3 && parser.next() == XmlPullParser.END_TAG && "path".equals(parser.getName())
                && parser.next() == XmlPullParser.END_TAG && "vector".equals(parser.getName())
                && parser.next() == XmlPullParser.END_DOCUMENT;
    }

    private static String sha256(String value) {
        if (value == null) return "";
        try {
            byte[] hash = java.security.MessageDigest.getInstance("SHA-256")
                    .digest(value.getBytes(java.nio.charset.StandardCharsets.UTF_8));
            StringBuilder result = new StringBuilder(hash.length * 2);
            for (byte b : hash) {
                int n = b & 255;
                result.append(Character.forDigit(n >>> 4, 16)).append(Character.forDigit(n & 15, 16));
            }
            return result.toString();
        } catch (java.security.NoSuchAlgorithmException e) {
            android.util.Log.w("AuroraStyle", "ACL aurora-style: SHA-256 unavailable", e);
            return "";
        }
    }

    static final class Recognizer {
        static final int MAX_PENDING = 32, MAX_CACHED = 256;
        private final java.util.LinkedHashMap<Key, Entry> cache = new java.util.LinkedHashMap<>(32, 0.75f, true);
        private final java.util.HashSet<String> reported = new java.util.HashSet<>();
        final java.util.concurrent.ThreadPoolExecutor worker;
        private volatile boolean disabled;

        Recognizer() {
            worker = new java.util.concurrent.ThreadPoolExecutor(0, 1, 2, java.util.concurrent.TimeUnit.SECONDS,
                    new java.util.concurrent.ArrayBlockingQueue<Runnable>(MAX_PENDING), work -> {
                Thread thread = new Thread(() -> {
                    try {
                        android.os.Process.setThreadPriority(android.os.Process.THREAD_PRIORITY_BACKGROUND);
                    } catch (RuntimeException | LinkageError e) {
                        reportOnce("background icon priority unavailable", e);
                    }
                    work.run();
                }, "acl-icon-recognizer");
                thread.setDaemon(true);
                thread.setPriority(Thread.MIN_PRIORITY);
                return thread;
            }, new java.util.concurrent.ThreadPoolExecutor.AbortPolicy());
        }

        static final class Match {
            final String icon;
            final boolean byContour, white;
            Match(String icon, boolean byContour, boolean white) {
                this.icon = icon;
                this.byContour = byContour;
                this.white = white;
            }
        }

        private static final class Key {
            final String name, path;
            Key(String name, String path) { this.name = name; this.path = path; }
            @Override public int hashCode() {
                return 31 * (name == null ? 0 : name.hashCode()) + (path == null ? 0 : path.hashCode());
            }
            @Override public boolean equals(Object other) {
                if (!(other instanceof Key)) return false;
                Key key = (Key) other;
                return java.util.Objects.equals(name, key.name) && java.util.Objects.equals(path, key.path);
            }
        }

        private static final class Entry {
            volatile Match match;
            volatile boolean done;
        }

        Match lookup(String name, String path) {
            if ((name == null && path == null) || (name != null && name.length() > 192)
                    || (path != null && path.length() > 4096)) return null;
            Key key = new Key(name, path);
            Entry entry;
            synchronized (cache) {
                entry = cache.get(key);
                if (entry != null) return entry.match;
                if (disabled) return null;
                if (cache.size() >= MAX_CACHED) {
                    java.util.Iterator<Entry> oldest = cache.values().iterator();
                    while (oldest.hasNext()) {
                        if (oldest.next().done) { oldest.remove(); break; }
                    }
                    if (cache.size() >= MAX_CACHED) return null;
                }
                entry = new Entry();
                cache.put(key, entry);
            }
            final Entry pending = entry;
            try {
                worker.execute(() -> {
                    try {
                        pending.match = classify(key.name, key.path);
                        if (pending.match != null) reportOnce(pending.match.byContour
                                ? "background icon contour recognized" : "background icon name recognized", null);
                    } catch (RuntimeException | LinkageError e) {
                        reportOnce("background icon recognition unavailable", e);
                    } finally {
                        pending.done = true;
                    }
                });
            } catch (java.util.concurrent.RejectedExecutionException e) {
                synchronized (cache) { cache.remove(key, pending); }
                reportOnce("background icon queue full", null);
            } catch (RuntimeException | LinkageError e) {
                disabled = true;
                synchronized (cache) { cache.remove(key, pending); }
                worker.getQueue().clear();
                reportOnce("background icon recognition unavailable", e);
            }
            return null;
        }

        private void reportOnce(String event, Throwable failure) {
            synchronized (reported) {
                if (!reported.add(event)) return;
            }
            String message = "ACL aurora-style: " + event;
            if (failure == null) android.util.Log.i("AuroraStyle", message);
            else android.util.Log.w("AuroraStyle", message, failure);
        }

        static Match classify(String name, String path) {
            if (name != null) {
                String tokens = "_" + name + "_";
                for (String excluded : new String[] {"launcher", "logo", "brand", "splash", "badge", "background",
                        "texture", "spinner", "progress", "test", "frame", "animate", "disabled", "pressed",
                        "selected", "unselected", "on", "off"})
                    if (tokens.contains("_" + excluded + "_")) return null;
            }
            Match named = nameMatch(name);
            if (path != null) {
                String hash = sha256(path);
                for (VectorSpec spec : VECTOR_SPECS) {
                    if (spec.pathHash.equals(hash))
                        return named != null && !named.icon.equals(spec.icon) ? null : new Match(spec.icon, true, false);
                }
            }
            return named;
        }

        private static Match nameMatch(String name) {
            if (name == null || name.startsWith("abc_") || name.endsWith("_") || name.contains("__")) return null;
            String[] parts = name.split("_");
            int start = 0, end = parts.length;
            boolean namespaced = end > 1 && !iconPrefix(parts[0]) && iconPrefix(parts[1]);
            if (namespaced) {
                if (normalizedIconFor(parts[0]) != null) return null;
                start++;
            }
            if (start == end || !iconPrefix(parts[start])) return null;
            boolean filled = false;
            do {
                filled |= "fill".equals(parts[start]) || "filled".equals(parts[start]);
                start++;
            } while (start < end && (iconPrefix(parts[start]) || "experimental".equals(parts[start])
                    || "action".equals(parts[start]) || "media".equals(parts[start])));
            boolean white = false, black = false;
            while (end > start && iconSuffix(parts[end - 1])) {
                white |= "white".equals(parts[end - 1]);
                black |= "black".equals(parts[end - 1]);
                end--;
            }
            if (start == end || (namespaced && end == parts.length) || (white && black)) return null;
            StringBuilder role = new StringBuilder(parts[start]);
            for (int i = start + 1; i < end; i++) role.append('_').append(parts[i]);
            String semantic = role.toString();
            String icon = "x".equals(semantic) ? SystemThemeIcons.CLOSE : normalizedIconFor(semantic);
            if (filled) {
                if ("favorite".equals(semantic)) icon = SystemThemeIcons.FAVORITE_SELECTED;
                else if ("bookmark".equals(semantic)) icon = SystemThemeIcons.BOOKMARK_ACTIVE;
                else return null;
            }
            return icon == null ? null : new Match(icon, false, white);
        }

        private static boolean iconPrefix(String token) {
            switch (token) {
            case "ic": case "icon": case "baseline": case "outline": case "outlined":
            case "round": case "rounded": case "sharp": case "twotone": case "fill": case "filled": return true;
            default: return false;
            }
        }

        private static boolean iconSuffix(String token) {
            switch (token) {
            case "white": case "black": case "dark": case "light": case "vd": case "vector":
            case "theme": case "themed": case "material": case "mtrl": case "alpha": return true;
            default:
                String size = token.endsWith("dp") ? token.substring(0, token.length() - 2) : token;
                switch (size) {
                case "16": case "18": case "20": case "24": case "28": case "30": case "32":
                case "36": case "40": case "48": case "64": case "96": return true;
                default: return false;
                }
            }
        }
    }

    private static boolean isIconSized(Drawable drawable) {
        int width = drawable.getIntrinsicWidth(), height = drawable.getIntrinsicHeight();
        return width >= 8 && height >= 8 && width <= 256 && height <= 256
                && width <= 2 * height && height <= 2 * width;
    }

    private static synchronized void reportUnavailable() {
        if (!sUnavailableLogged) {
            sUnavailableLogged = true;
            android.util.Log.w("AuroraStyle", "ACL aurora-style: system icon unavailable");
        }
    }

    private static synchronized void reportDrawn() {
        if (!sDrawnLogged) {
            sDrawnLogged = true;
            android.util.Log.i("AuroraStyle", "ACL aurora-style: system icon drawn");
        }
    }

    /** Receives one tab-separated line per icon-sized drawable left unchanged:
     *  package/name, reason (unmapped, mirrored, stateful), normalized name, size in pixels and drawable kind. */
    interface UnmappedSink { void record(String line); }

    static final String UNMAPPED_FILE = "acl_unmapped_icons.tsv";
    private static final int MAX_UNMAPPED_PER_PROCESS = 300;
    static final java.util.HashSet<Integer> sUnmappedSeen = new java.util.HashSet<>();
    static volatile UnmappedSink sUnmappedSink = new FileUnmappedSink(null);

    private static void recordUnmapped(Resources resources, int id, String name, Drawable original, String reason) {
        UnmappedSink sink = sUnmappedSink;
        if (sink == null) return;
        if (!isIconSized(original)) return;
        int width = original.getIntrinsicWidth(), height = original.getIntrinsicHeight();
        synchronized (sUnmappedSeen) {
            if (sUnmappedSeen.size() >= MAX_UNMAPPED_PER_PROCESS || !sUnmappedSeen.add(id)) return;
        }
        String packageName;
        try {
            if (name == null) name = resources.getResourceEntryName(id);
            packageName = resources.getResourcePackageName(id);
        } catch (RuntimeException e) {
            return;
        }
        if (name == null || packageName == null || name.startsWith("ic_launcher")) return;
        sink.record(packageName + "/" + name + "\t" + reason + "\t" + normalizeName(name) + "\t"
                + width + "x" + height + "\t" + (original instanceof VectorDrawable ? "vector" : "bitmap"));
    }

    /** Appends unmapped icons to the app's data folder off the drawing thread, once per package/name/reason
     *  across launches, so mappings can be added from what real apps use. */
    static final class FileUnmappedSink implements UnmappedSink {
        private static final int MAX_LINES = 1000, MAX_PENDING = 64;
        private final java.util.ArrayDeque<String> pending = new java.util.ArrayDeque<>();
        private final Object io = new Object();
        private java.io.File file;
        private java.util.HashSet<String> persisted;
        private boolean running, reported;
        private volatile boolean disabled;

        FileUnmappedSink(java.io.File file) { this.file = file; }

        @Override public void record(String line) {
            synchronized (this) {
                if (disabled || pending.size() >= MAX_PENDING) return;
                pending.add(line);
                if (running) return;
                running = true;
            }
            Thread writer = new Thread(this::drain, "acl-unmapped-icons");
            writer.setDaemon(true);
            writer.setPriority(Thread.MIN_PRIORITY);
            try {
                writer.start();
            } catch (Throwable e) {
                synchronized (this) {
                    disabled = true;
                    running = false;
                    pending.clear();
                }
            }
        }

        private void drain() {
            while (true) {
                String line;
                synchronized (this) {
                    line = pending.poll();
                    if (line == null) {
                        running = false;
                        return;
                    }
                }
                write(line);
            }
        }

        /** Writes on the calling thread: the writer thread's step, and the host test's. */
        void write(String line) {
            synchronized (io) {
                if (disabled) return;
                try {
                    if (persisted == null) {
                        if (file == null) file = new java.io.File(megler.Native.dataDir(), UNMAPPED_FILE);
                        persisted = new java.util.HashSet<>();
                        if (file.isFile()) {
                            try (java.io.BufferedReader in = new java.io.BufferedReader(new java.io.InputStreamReader(
                                    new java.io.FileInputStream(file), java.nio.charset.StandardCharsets.UTF_8))) {
                                for (String old; (old = in.readLine()) != null; ) persisted.add(keyOf(old));
                            }
                        }
                    }
                    if (persisted.size() >= MAX_LINES || !persisted.add(keyOf(line))) return;
                    try (java.io.FileOutputStream out = new java.io.FileOutputStream(file, true)) {
                        out.write((line + "\n").getBytes(java.nio.charset.StandardCharsets.UTF_8));
                    }
                    if (!reported) {
                        reported = true;
                        android.util.Log.i("AuroraStyle", "ACL aurora-style: unmapped icon recorded");
                    }
                } catch (java.io.IOException | RuntimeException | LinkageError e) {
                    disabled = true;
                    synchronized (this) { pending.clear(); }
                    try {
                        android.util.Log.w("AuroraStyle", "ACL aurora-style: unmapped icon file unavailable: " + e);
                    } catch (Throwable ignored) {
                    }
                }
            }
        }

        private static String keyOf(String line) {
            int first = line.indexOf('\t');
            int second = first < 0 ? -1 : line.indexOf('\t', first + 1);
            return second < 0 ? line : line.substring(0, second);
        }
    }

    static final class IconBitmap extends BitmapDrawable {
        private BitmapDrawable original;
        private final Bitmap systemBitmap;
        private final ColorFilter whiteFilter;
        private final String iconName;

        IconBitmap(BitmapDrawable original, Bitmap bitmap) {
            this(original, bitmap, false);
        }
        IconBitmap(BitmapDrawable original, Bitmap bitmap, boolean whiteFill) {
            this(original, bitmap, whiteFill, null);
        }
        IconBitmap(BitmapDrawable original, Bitmap bitmap, boolean whiteFill, String iconName) {
            super(bitmap);
            this.original = original;
            this.systemBitmap = bitmap;
            this.iconName = iconName;
            this.whiteFilter = whiteFill ? new PorterDuffColorFilter(0xffffffff, android.graphics.PorterDuff.Mode.SRC_IN) : null;
            setAlpha(original.getAlpha());
            setTintList(original.meglerTintList());
            setTintMode(original.meglerTintMode());
            setColorFilter(original.getColorFilter());
            setFilterBitmap(original.isFilterBitmap());
            setChangingConfigurations(original.getChangingConfigurations());
        }
        @Override public int getIntrinsicWidth() {
            return getBitmap() == systemBitmap ? original.getIntrinsicWidth() : super.getIntrinsicWidth();
        }
        @Override public int getIntrinsicHeight() {
            return getBitmap() == systemBitmap ? original.getIntrinsicHeight() : super.getIntrinsicHeight();
        }
        @Override public int getMinimumWidth() {
            return getBitmap() == systemBitmap ? original.getMinimumWidth() : super.getMinimumWidth();
        }
        @Override public int getMinimumHeight() {
            return getBitmap() == systemBitmap ? original.getMinimumHeight() : super.getMinimumHeight();
        }
        @Override public boolean getPadding(Rect padding) { return original.getPadding(padding); }
        @Override public android.graphics.Insets getOpticalInsets() { return original.getOpticalInsets(); }
        @Override public void setTargetDensity(int density) {
            super.setTargetDensity(density);
            BitmapDrawable geometry = new BitmapDrawable(original.getBitmap());
            geometry.setChangingConfigurations(original.getChangingConfigurations());
            original = geometry;
            original.setTargetDensity(density);
        }
        @Override public ConstantState getConstantState() {
            if (getBitmap() != systemBitmap) return super.getConstantState();
            return new ConstantState() {
                @Override public Drawable newDrawable() {
                    IconBitmap copy = new IconBitmap(original, systemBitmap, whiteFilter != null, iconName);
                    copy.setAlpha(getAlpha());
                    copy.setTintList(meglerTintList());
                    copy.setTintMode(meglerTintMode());
                    copy.setColorFilter(getColorFilter());
                    copy.setFilterBitmap(isFilterBitmap());
                    copy.setAntiAlias(hasAntiAlias());
                    copy.setGravity(getGravity());
                    copy.setTileModeXY(getTileModeX(), getTileModeY());
                    copy.setChangingConfigurations(IconBitmap.this.getChangingConfigurations());
                    return copy;
                }
                @Override public Drawable newDrawable(Resources resources) {
                    IconBitmap copy = (IconBitmap) newDrawable();
                    if (resources != null) copy.setTargetDensity(resources.getDisplayMetrics().densityDpi);
                    return copy;
                }
                @Override public int getChangingConfigurations() {
                    return IconBitmap.this.getChangingConfigurations();
                }
            };
        }
        @Override protected ColorFilter meglerTintFilter() {
            ColorFilter filter = super.meglerTintFilter();
            return filter == null && getBitmap() == systemBitmap ? whiteFilter : filter;
        }
        @Override public void draw(Canvas canvas) {
            Bitmap bitmap = getBitmap();
            if (getBounds().isEmpty() || bitmap == null || bitmap.isRecycled()) return;
            super.draw(canvas);
            if (bitmap == systemBitmap) reportDrawn();
        }
    }

    static final class IconVector extends VectorDrawable {
        private final Drawable original;
        private final Bitmap bitmap;
        private final boolean whiteFill;
        private final String iconName;
        private final Paint paint = new Paint(Paint.FILTER_BITMAP_FLAG);

        IconVector(VectorDrawable original, Bitmap bitmap) {
            this(original, bitmap, false);
        }
        IconVector(VectorDrawable original, Bitmap bitmap, boolean whiteFill) {
            this(original, bitmap, whiteFill, null);
        }
        IconVector(VectorDrawable original, Bitmap bitmap, boolean whiteFill, String iconName) {
            this.original = original;
            this.bitmap = bitmap;
            this.whiteFill = whiteFill;
            this.iconName = iconName;
            setAlpha(original.getAlpha());
            setAutoMirrored(original.isAutoMirrored());
            setLayoutDirection(original.getLayoutDirection());
            setTintList(original.meglerTintList());
            setTintMode(original.meglerTintMode());
            setColorFilter(original.getColorFilter());
            setChangingConfigurations(original.getChangingConfigurations());
            setState(original.getState());
        }
        @Override public int getIntrinsicWidth() { return original.getIntrinsicWidth(); }
        @Override public int getIntrinsicHeight() { return original.getIntrinsicHeight(); }
        @Override public int getMinimumWidth() { return original.getMinimumWidth(); }
        @Override public int getMinimumHeight() { return original.getMinimumHeight(); }
        @Override public boolean getPadding(Rect padding) { return original.getPadding(padding); }
        @Override public android.graphics.Insets getOpticalInsets() { return original.getOpticalInsets(); }
        @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }
        @Override public ConstantState getConstantState() {
            return new ConstantState() {
                @Override public Drawable newDrawable() {
                    IconVector copy = new IconVector((VectorDrawable) original, bitmap, whiteFill, iconName);
                    copy.setAlpha(getAlpha());
                    copy.setTintList(meglerTintList());
                    copy.setTintMode(meglerTintMode());
                    copy.setColorFilter(getColorFilter());
                    copy.setAutoMirrored(isAutoMirrored());
                    copy.setLayoutDirection(IconVector.this.getLayoutDirection());
                    copy.setChangingConfigurations(IconVector.this.getChangingConfigurations());
                    return copy;
                }
                @Override public Drawable newDrawable(Resources resources) { return newDrawable(); }
                @Override public int getChangingConfigurations() {
                    return IconVector.this.getChangingConfigurations();
                }
            };
        }
        @Override public void draw(Canvas canvas) {
            Rect bounds = getBounds();
            if (bounds.isEmpty() || bitmap.isRecycled()) return;
            paint.setAlpha(getAlpha());
            ColorFilter filter = getColorFilter();
            ColorStateList tint = meglerTintList();
            if (filter == null && tint != null) {
                filter = new PorterDuffColorFilter(tint.getColorForState(getState(), tint.getDefaultColor()),
                        meglerTintMode());
            } else if (filter == null && whiteFill) {
                filter = new PorterDuffColorFilter(0xffffffff, android.graphics.PorterDuff.Mode.SRC_IN);
            }
            paint.setColorFilter(filter);
            if (isAutoMirrored() && getLayoutDirection() == android.view.View.LAYOUT_DIRECTION_RTL) {
                int saved = canvas.save();
                canvas.translate(bounds.left + bounds.right, 0);
                canvas.scale(-1, 1);
                canvas.drawBitmap(bitmap, null, bounds, paint);
                canvas.restoreToCount(saved);
                meglerReportMirrored();
            } else {
                canvas.drawBitmap(bitmap, null, bounds, paint);
            }
            reportDrawn();
        }
    }
}
