// TheGreatMe BLE companion page.
//
// GATT contract (compatible with zhaohuaxiaoy/folo-ai-passport-voice):
//   Service A2B0, CTRL A2B1 (write), EVENT A2B2 (notify), MIC A2B3 (notify),
//   SPEAKER A2B4 (write). The phone writes the board/chat snapshot to CTRL.
// Holding UP opens the chat page and routes microphone audio to HQ conversation.
// Holding DOWN records a private log entry without requesting a reply. HQ speech
// returns over SPEAKER for local playback.
#include "demo.h"
#include "demo_radio.h"
#include "adpcm.h"
#include "passport_protocol.h"
#include "passport_host.h"
#include "passport_theme.h"
#include "passport_settings.h"
#include "bsp_audio.h"
#include "bsp_display.h"
#ifdef PASSPORT_M5STACK
#include "bsp_battery.h"
#include "passport_touch.h"
#endif
#include "esp_pm.h"
#include "ui_pixel.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "host/ble_att.h"
#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#include "host/ble_hs.h"
#include "host/ble_hs_mbuf.h"
#include "host/ble_store.h"
#include "host/util/util.h"
#include "lvgl.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

#include <stdbool.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// ESP-IDF's NimBLE port provides the persistent store implementation but does
// not install its callbacks automatically. The encrypted GATT characteristics
// require these callbacks so the iPhone and Passport retain the same bond.
void ble_store_config_init(void);

static const char *TAG = "thegreatme_ble";
#ifndef PASSPORT_DEVICE_NAME
#define PASSPORT_DEVICE_NAME "AI Passport"
#endif
static const char *DEVICE_NAME = PASSPORT_DEVICE_NAME;
#define PASSPORT_UI_VERSION "0.5"
LV_FONT_DECLARE(lv_font_terminal_zh_16);
LV_FONT_DECLARE(lv_font_terminal_extra_16);

#define CTRL_CHARACTERISTIC_UUID 0xA2B1
#define EVENT_CHARACTERISTIC_UUID 0xA2B2
#define AUDIO_CHARACTERISTIC_UUID 0xA2B3
#define SPEAKER_CHARACTERISTIC_UUID 0xA2B4
#define AUDIO_CHUNK_HEADER_BYTES 2
#define AUDIO_CHUNK_LAST 0x80
#define AUDIO_CHUNK_INDEX_MASK 0x7F
#define NOTIFY_RETRY_BUDGET_MS 50
#define VOICE_BAR_COUNT 7
#define CONNECTION_SIGNAL_BAR_COUNT 4
#define VOICE_FEEDBACK_MS 1600
#ifdef PASSPORT_M5STACK
#define CHAT_ANSWER_HEIGHT (s_round ? 70 : 60)
#define CHAT_ANSWER_RECORDING_HEIGHT CHAT_ANSWER_HEIGHT
#define PASSPORT_AUDIO_STACK 8192
#define GOAL_KEY "A"
#define LOG_KEY "B"
#else
#define CHAT_ANSWER_HEIGHT 120
#define CHAT_ANSWER_RECORDING_HEIGHT 78
#define PASSPORT_AUDIO_STACK 4096
#define GOAL_KEY "↑"
#define LOG_KEY "↓"
#endif
#define SPEAKER_CONTROL_SEQUENCE 0xFF
#define SPEAKER_CONTROL_START 0xA0
#define SPEAKER_CONTROL_END 0xA1
#define SPEAKER_QUEUE_DEPTH 6
#define SPEAKER_PREFILL_BLOCKS 3
#define SPEAKER_COMPACT_SAMPLE_RATE 8000
#define SPEAKER_COMPACT_BLOCK_SAMPLES 800
#define SPEAKER_COMPACT_BLOCK_BYTES \
    (ADPCM_HEADER_BYTES + (SPEAKER_COMPACT_BLOCK_SAMPLES / 2))
#define RECORDING_CUE_AMPLITUDE 5200
#define RECORDING_CUE_CHUNK_SAMPLES 160
// A second host must declare its role (H:P/S/A) soon after connecting.
#define CANDIDATE_DECLARE_TIMEOUT_MS 30000
// A refused host gets this long to read the busy error and disconnect itself.
#define CANDIDATE_REJECT_GRACE_MS 1500
// After refusing an app that predates role lines, stop inviting takeovers
// for a while so that app does not reconnect every second.
#define LEGACY_TAKEOVER_PAUSE_MS 30000
#define UI_NVS_NAMESPACE "passport_ui"
// Settings are saved after a short pause so repeated key presses or a
// color being dragged in the app do not rewrite flash each time.
#define UI_SAVE_DELAY_US (1500 * 1000)
// Hosts that predate the D: line are always the iPhone app.
#define DEFAULT_HOST_NAME "iPhone"

typedef enum {
    BLE_PAGE_OFF = 0,
    BLE_PAGE_STARTING,
    BLE_PAGE_ADVERTISING,
    BLE_PAGE_CONNECTED,
    BLE_PAGE_FAILED,
} ble_page_state_t;

typedef enum {
    COMPANION_PAGE_DASHBOARD = 0,
    COMPANION_PAGE_CONVERSATION,
    COMPANION_PAGE_SETTINGS,
} companion_page_t;

typedef enum {
    PTT_ROUTE_NONE = 0,
    PTT_ROUTE_CONVERSATION,
    PTT_ROUTE_LOG,
} ptt_route_t;

typedef enum {
    CUE_NONE, CUE_SENT, CUE_SAVED, CUE_FAILED, CUE_NO_HOST,
} feedback_cue_t;

// A conversation can still be refused after the app acknowledged the transcript.
#define WAITING_FOR_ANSWER (-1)

typedef struct {
    bool end;
    uint16_t length;
    uint8_t block[ADPCM_BLOCK_BYTES];
} speaker_queue_item_t;

// All four skins use the same single-color terminal structure.
typedef struct {
    const char *name;
    uint32_t background;
    uint32_t surface;
    uint32_t primary;
    uint32_t secondary;
    uint32_t accent;
    uint32_t track;
    uint32_t border;
    uint8_t glow_opacity;
} companion_theme_t;

static const companion_theme_t companion_themes[] = {
    { "琥珀", 0x050200, 0x090400, 0xFF9D00, 0xA85800, 0xFFB000, 0x2B1000, 0xFF8A00, 48 },
    { "黑色", 0x030303, 0x080808, 0xEFE7D2, 0x77736B, 0xFFFFFF, 0x222222, 0xD8D0BE, 18 },
    { "暖白", 0xF4F0E8, 0xF9F6F0, 0x181716, 0x6A655F, 0x000000, 0xDDD6CB, 0x1C1A18, 0 },
    { "数码绿", 0x000600, 0x001000, 0x3CFF6B, 0x168A35, 0xA0FFB2, 0x06260F, 0x21D94F, 44 },
};
#define COMPANION_THEME_COUNT (sizeof(companion_themes) / sizeof(companion_themes[0]))

typedef struct {
    const char *app_name;
    const char *terminal_name;
    const char *theme_names[COMPANION_THEME_COUNT];
    const char *custom_theme_name;
    const char *goal_labels[3];
    const char *goal_placeholders[3];
    const char *insight_title;
    const char *wait_insight;
    const char *navigation;
    const char *footer;
    const char *user_fallback;
    const char *hq_name;
    const char *chat_hold;
    const char *chat_hq_speaking;
    const char *chat_transcribing;
    const char *chat_hq_typing;
    const char *chat_continue;
    const char *chat_disconnected;
    const char *settings_title;
    const char *connection_title;
    const char *waiting_host;
    const char *connected_host; // printf format: %s is the host device

    const char *firmware_title;
    const char *theme_title;
    const char *volume_title;
    const char *settings_controls;
    const char *voice_recording;
    const char *voice_log_recording;
    const char *voice_release_send;
    const char *voice_release_log;
    const char *voice_connecting;
    const char *voice_wait_phone;
    const char *voice_release_cancel;
    const char *voice_phone_linking;
    const char *voice_log_sent;
    const char *voice_transcribing;
    const char *voice_log_transcribing;
    const char *voice_no_host;
    const char *voice_no_phone;
    const char *voice_enable_hint;
    const char *log_saved;
    const char *log_retry;
} companion_copy_t;

static const companion_copy_t companion_copies[] = {
    [PASSPORT_LANGUAGE_ZH_HANS] = {
        "伟大的我", "特工终端", { "琥珀", "黑色", "暖白", "数码绿" }, "自定义",
        { "本周目标", "本月目标", "年度目标" },
        { "等待本周目标", "等待本月目标", "等待年度目标" },
        "今日洞察", "等待今日洞察", "↑ 切换目标  ↓ 翻页",
        "长按 ↑总部对话 ↓记录日志", "你", "总部", "长按 " GOAL_KEY " 对话", "总部说话中",
        "听写中", "总部输入中", "长按 " GOAL_KEY " 继续", "连接中断", "系统设置", "连接状态",
        "[等待 App 连接]", "● 已连接 %s", "固件版本", "主题选择",
        "音量", "上下:音量  确定:主题\n双击确定:返回", "● 录音中", "● 记录日志", "松开发送",
        "松开记录", "连接中", "● 等待 App 联动", "松开取消",
        "联动中，松开可取消", "√ 已发送", "听写中", "正在转写",
        "未连接 App", "！ 尚未连接 App", "请先在 App 开启护照联动",
        "√ 已记录", "请重试",
    },
    [PASSPORT_LANGUAGE_ZH_HANT] = {
        "偉大的我", "特工終端", { "琥珀", "黑色", "暖白", "數碼綠" }, "自選",
        { "本週目標", "本月目標", "年度目標" },
        { "等待本週目標", "等待本月目標", "等待年度目標" },
        "今日洞察", "等待今日洞察", "↑ 切換目標  ↓ 翻頁",
        "長按 ↑總部對話 ↓記錄日誌", "你", "總部", "長按 " GOAL_KEY " 對話", "總部說話中",
        "聽寫中", "總部輸入中", "長按 " GOAL_KEY " 繼續", "連線中斷", "系統設定", "連線狀態",
        "[等待 App 連線]", "● 已連線 %s", "韌體版本", "主題選擇",
        "音量", "上下:音量  確定:主題\n雙擊確定:返回", "● 錄音中", "● 記錄日誌", "鬆開傳送",
        "鬆開記錄", "連線中", "● 等待 App 連動", "鬆開取消",
        "連動中，鬆開可取消", "√ 已傳送", "聽寫中", "正在轉寫",
        "未連線 App", "！ 尚未連線 App", "請先在 App 開啟護照連動",
        "√ 已記錄", "請重試",
    },
    [PASSPORT_LANGUAGE_EN] = {
        "THE GREAT ME", "AGENT TERMINAL", { "AMBER", "BLACK", "WARM WHITE", "DIGITAL GREEN" }, "CUSTOM",
        { "WEEKLY GOAL", "MONTHLY GOAL", "ANNUAL GOAL" },
        { "Waiting for weekly goal", "Waiting for monthly goal", "Waiting for annual goal" },
        "DAILY INSIGHT", "Waiting for today's insight", "↑ Goals   ↓ Pages",
        "Hold ↑ HQ   ↓ Log", "YOU", "HQ", "Hold " GOAL_KEY " to talk", "HQ speaking",
        "Transcribing", "HQ typing", "Hold " GOAL_KEY " to continue", "Connection lost", "SYSTEM SETTINGS",
        "CONNECTION", "[WAITING FOR APP]", "● %s CONNECTED", "FIRMWARE", "THEME",
        "VOLUME", "UP/DOWN: Volume  OK: Theme\nOKx2: Back", "● RECORDING", "● RECORDING LOG", "Release to send",
        "Release to log", "Connecting", "● WAITING FOR APP", "Release to cancel",
        "Linking; release to cancel", "√ SENT", "Transcribing",
        "Transcribing", "No app connected", "! APP NOT CONNECTED", "Enable AI Passport in the app",
        "√ SAVED", "TRY AGAIN",
    },
    [PASSPORT_LANGUAGE_ES] = {
        "MI GRAN YO", "TERMINAL DE AGENTE", { "ÁMBAR", "NEGRO", "BLANCO", "VERDE DIGITAL" }, "PERSONAL",
        { "OBJETIVO SEMANAL", "OBJETIVO MENSUAL", "OBJETIVO ANUAL" },
        { "Esperando objetivo semanal", "Esperando objetivo mensual", "Esperando objetivo anual" },
        "IDEA DEL DÍA", "Esperando la idea de hoy", "↑ Metas   ↓ Páginas",
        "Mantén ↑ HQ  ↓ Diario", "TÚ", "HQ", "Mantén " GOAL_KEY " para hablar", "HQ está hablando",
        "Transcribiendo", "HQ está escribiendo", "Mantén " GOAL_KEY " para seguir", "Conexión perdida",
        "AJUSTES", "CONEXIÓN", "[ESPERANDO LA APP]", "● %s CONECTADO", "FIRMWARE", "TEMA",
        "VOLUMEN", "UP/DOWN: Vol.  OK: Tema\nOKx2: Volver", "● GRABANDO", "● GRABANDO", "Suelta para enviar",
        "Suelta para guardar", "Conectando", "● ESPERANDO LA APP", "Suelta para cancelar",
        "Conectando; suelta para cancelar", "√ ENVIADO", "Transcribiendo",
        "Transcribiendo", "Sin app conectada", "! APP SIN CONEXIÓN", "Activa AI Passport en la app",
        "√ GUARDADO", "REINTENTAR",
    },
    [PASSPORT_LANGUAGE_FR] = {
        "LE GRAND MOI", "TERMINAL D'AGENT", { "AMBRE", "NOIR", "BLANC CHAUD", "VERT NUMÉRIQUE" }, "PERSO",
        { "OBJECTIF SEMAINE", "OBJECTIF MENSUEL", "OBJECTIF ANNUEL" },
        { "Objectif semaine en attente", "Objectif mensuel en attente", "Objectif annuel en attente" },
        "IDÉE DU JOUR", "En attente du jour", "↑ Objectifs   ↓ Pages",
        "Tenir ↑ HQ  ↓ Journal", "VOUS", "HQ", "Tenir " GOAL_KEY " pour parler", "HQ parle",
        "Transcription", "HQ écrit", "Tenir " GOAL_KEY " pour continuer", "Connexion perdue", "RÉGLAGES",
        "CONNEXION", "[APP EN ATTENTE]", "● %s CONNECTÉ", "FIRMWARE", "THÈME",
        "VOLUME", "UP/DOWN: Vol.  OK: Thème\nOKx2: Retour", "● ENREGISTREMENT", "● ENREGISTREMENT", "Relâcher pour envoyer",
        "Relâcher pour noter", "Connexion", "● APP EN ATTENTE", "Relâcher pour annuler",
        "Connexion; relâcher pour annuler", "√ ENVOYÉ", "Transcription",
        "Transcription", "Aucune app", "! APP NON CONNECTÉE", "Activez AI Passport dans l'app",
        "√ ENREGISTRÉ", "RÉESSAYER",
    },
    [PASSPORT_LANGUAGE_DE] = {
        "MEIN GROSSES ICH", "AGENTENTERMINAL", { "BERNSTEIN", "SCHWARZ", "WARMWEISS", "DIGITALGRÜN" }, "EIGENE",
        { "WOCHENZIEL", "MONATSZIEL", "JAHRESZIEL" },
        { "Warte auf Wochenziel", "Warte auf Monatsziel", "Warte auf Jahresziel" },
        "TAGESIMPULS", "Warte auf Tagesimpuls", "↑ Ziele   ↓ Seiten",
        "Halten ↑ HQ  ↓ Notiz", "DU", "HQ", GOAL_KEY " halten zum Reden", "HQ spricht",
        "Transkription", "HQ schreibt", GOAL_KEY " halten für mehr", "Verbindung getrennt", "EINSTELLUNGEN",
        "VERBINDUNG", "[WARTE AUF APP]", "● %s VERBUNDEN", "FIRMWARE", "THEMA",
        "LAUTSTÄRKE", "UP/DOWN: Ton  OK: Thema\n2xOK: Zurück", "● AUFNAHME", "● NOTIZ AUFNEHMEN", "Loslassen zum Senden",
        "Loslassen zum Sichern", "Verbinden", "● WARTE AUF APP", "Loslassen: Abbruch",
        "Verbindung; loslassen: Abbruch", "√ GESENDET", "Transkription",
        "Transkription", "Keine App", "! APP NICHT VERBUNDEN", "AI Passport in der App aktivieren",
        "√ GESPEICHERT", "ERNEUT VERSUCHEN",
    },
    [PASSPORT_LANGUAGE_KO] = {
        "위대한 나", "요원 단말기", { "호박색", "검정", "따뜻한 흰색", "디지털 그린" }, "내 색상",
        { "주간 목표", "월간 목표", "연간 목표" },
        { "주간 목표 대기 중", "월간 목표 대기 중", "연간 목표 대기 중" },
        "오늘의 통찰", "오늘의 통찰 대기", "↑ 목표   ↓ 페이지",
        "길게 ↑ 대화  ↓ 기록", "나", "HQ", GOAL_KEY " 길게 대화", "HQ 말하는 중",
        "받아쓰기 중", "HQ 입력 중", GOAL_KEY " 길게 계속", "연결 끊김", "시스템 설정", "연결 상태",
        "[APP 대기]", "● %s 연결됨", "펌웨어 버전", "테마 선택",
        "음량", "UP/DOWN: 음량  OK: 테마\nOKx2: 돌아가기", "● 녹음 중", "● 기록 중", "놓아서 보내기",
        "놓아서 기록", "연결 중", "● APP 대기", "놓아서 취소",
        "연결 중; 놓아서 취소", "√ 전송됨", "받아쓰기 중", "받아쓰기 중",
        "APP 미연결", "! APP 미연결", "APP에서 AI Passport 켜기",
        "√ 기록됨", "다시 시도",
    },
    [PASSPORT_LANGUAGE_JA] = {
        "偉大な私", "エージェント端末", { "アンバー", "ブラック", "ウォーム白", "デジタル緑" }, "カスタム",
        { "今週の目標", "今月の目標", "年間目標" },
        { "今週の目標を待機", "今月の目標を待機", "年間目標を待機" },
        "今日の気づき", "今日の気づきを待機", "↑ 目標   ↓ 次のページ",
        "長押し ↑ 会話  ↓ 記録", "あなた", "HQ", "長押し " GOAL_KEY " 会話", "HQが発話中",
        "文字起こし中", "HQが入力中", "長押し " GOAL_KEY " 続ける", "接続が切れました", "システム設定", "接続状態",
        "[APP待機]", "● %s接続済み", "ファームウェア", "テーマ選択",
        "音量", "上下: 音量  OK: テーマ\nOKx2: 戻る", "● 録音中", "● 記録中", "離して送信",
        "離して記録", "接続中", "● APP待機", "離してキャンセル",
        "接続中; 離してキャンセル", "√ 送信済", "文字起こし中", "文字起こし中",
        "APP未接続", "! APP未接続", "APPでAI Passportを有効化",
        "√ 記録済", "再試行",
    },
};

static const companion_copy_t *copy_for_language(passport_language_t language)
{
    if (language < PASSPORT_LANGUAGE_ZH_HANS || language > PASSPORT_LANGUAGE_JA) {
        language = PASSPORT_LANGUAGE_ZH_HANS;
    }
    return &companion_copies[language];
}

static const ble_uuid16_t service_uuid = BLE_UUID16_INIT(0xA2B0);

#ifdef PASSPORT_M5STACK
static bool s_round;
static lv_obj_t *s_ring;
static lv_obj_t *s_battery_label;
static lv_obj_t *s_controls[3];
static lv_obj_t *s_control_labels[3];
static void update_controls(void);
#endif
static lv_obj_t *s_screen;
static lv_obj_t *s_header_box;
static lv_obj_t *s_brand_label;
static lv_obj_t *s_status_label;
static lv_obj_t *s_connection_signal_bars[CONNECTION_SIGNAL_BAR_COUNT];
static lv_obj_t *s_goal_card;
static lv_obj_t *s_goal_caption;
static lv_obj_t *s_goal_label;
static lv_obj_t *s_progress_bar;
static lv_obj_t *s_progress_label;
static lv_obj_t *s_nav_label;
static lv_obj_t *s_insight_card;
static lv_obj_t *s_insight_caption;
static lv_obj_t *s_insight_label;
static lv_obj_t *s_footer_label;
static lv_obj_t *s_voice_panel;
static lv_obj_t *s_voice_title;
static lv_obj_t *s_voice_hint;
static lv_obj_t *s_voice_bars[VOICE_BAR_COUNT];
static lv_obj_t *s_chat_card;
static lv_obj_t *s_chat_user_name_label;
static lv_obj_t *s_chat_user_label;
static lv_obj_t *s_chat_hq_name_label;
static lv_obj_t *s_chat_answer_view;
static lv_obj_t *s_chat_answer_label;
static lv_obj_t *s_chat_status_label;
static lv_obj_t *s_settings_card;
static lv_obj_t *s_settings_title_label;
static lv_obj_t *s_settings_connection_title_label;
static lv_obj_t *s_settings_theme_label;
static lv_obj_t *s_settings_ble_label;
static lv_obj_t *s_settings_firmware_title_label;
static lv_obj_t *s_settings_theme_title_label;
static lv_obj_t *s_settings_controls_label;
static lv_obj_t *s_settings_volume_title_label;
static lv_obj_t *s_settings_volume_label;
static lv_obj_t *s_settings_volume_bar;
static atomic_uint s_speaker_volume = PASSPORT_VOLUME_DEFAULT;
static lv_timer_t *s_timer;
static unsigned s_theme_index;
// A color pushed by the app becomes one extra skin after the presets.
static companion_theme_t s_custom_theme = { "自定义", 0, 0, 0, 0, 0, 0, 0, 0 };
static bool s_has_custom_theme;
static uint32_t s_custom_color;
static esp_timer_handle_t s_ui_save_timer;
static char s_host_name[PASSPORT_HOST_NAME_CAP + 1];
static unsigned s_scope_index;
static passport_insight_t s_insight; // Protected by s_board_lock.
static unsigned s_voice_anim_frame;
static passport_language_t s_ui_language;
static uint32_t s_voice_feedback_until;
static bool s_voice_feedback_sent;
static int8_t s_rendered_connection_signal;
static companion_page_t s_companion_page;
static companion_page_t s_settings_return_page;
static bool s_up_long_active;
static bool s_down_long_active;

static SemaphoreHandle_t s_host_stopped;
static volatile ble_page_state_t s_page_state;
static volatile int s_error;
static volatile bool s_page_active;
static volatile bool s_event_subscribed;
static volatile bool s_audio_subscribed;
static volatile bool s_ptt_active;
static volatile ptt_route_t s_ptt_route;
static atomic_int s_log_result;
// Arm one receipt after voice.end. The BLE callback never touches the codec.
static atomic_int s_expected_receipt;
static atomic_int s_feedback_cue;
static passport_host_warning_t s_host_warning; // LVGL and key callbacks share the UI lock.
static int s_visible_log_result;
static volatile bool s_recording;
static volatile uint8_t s_audio_level;
static volatile bool s_conversation_open_pending;
static volatile bool s_speaker_active;
static volatile bool s_speaker_abort;
static volatile bool s_speaker_prefill_pending;
static volatile bool s_speaker_end_received;
static bool s_initialized;
static uint8_t s_address_type;
// The active host receives voice events and audio and may write the board.
static uint16_t s_connection = BLE_HS_CONN_HANDLE_NONE;
// A second link that has not yet declared whether it may take over.
static uint16_t s_candidate = BLE_HS_CONN_HANDLE_NONE;
static volatile passport_host_role_t s_active_role = PASSPORT_HOST_ROLE_UNKNOWN;
static bool s_candidate_event_subscribed;
static bool s_candidate_audio_subscribed;
static bool s_takeover_paused;
static bool s_callouts_ready;
static struct ble_npl_callout s_candidate_callout;
static struct ble_npl_callout s_takeover_callout;
static struct ble_npl_callout s_adv_callout;
static struct ble_npl_callout s_setup_callout;
static bool s_synced;
static bool s_address_ready;
static bool s_fast_adv;
static uint16_t s_adv_interval;
static unsigned s_adv_retry_ms;
static bool s_app_attached;
static unsigned s_link_attempts;
static atomic_bool s_voice_ready;
static uint16_t s_ctrl_handle;
static uint16_t s_event_handle;
static uint16_t s_audio_handle;
static uint16_t s_speaker_handle;
static uint8_t s_audio_sequence;

static uint8_t s_speaker_block[ADPCM_BLOCK_BYTES];
static size_t s_speaker_block_length;
static uint8_t s_speaker_block_sequence;
static uint8_t s_speaker_expected_chunk;
static bool s_speaker_block_invalid;

static portMUX_TYPE s_board_lock = portMUX_INITIALIZER_UNLOCKED;
static passport_board_t s_board;
static volatile uint32_t s_board_revision;
static uint32_t s_dialogue_started_ms; // Protected by s_board_lock.
static uint32_t s_rendered_revision;

static SemaphoreHandle_t s_codec_lock;
static atomic_bool s_codec_warm;
static atomic_uint s_last_speaker_tick;
static uint32_t s_last_activity;
static unsigned s_backlight;
#ifdef CONFIG_PM_ENABLE
static esp_pm_lock_handle_t s_interactive_lock;
#endif
static TaskHandle_t s_audio_task;
static TaskHandle_t s_speaker_task;
static QueueHandle_t s_speaker_queue;

static int gap_event(struct ble_gap_event *event, void *arg);
static void update_voice_link(void);
static void wake_audio_task(void);
static int handle_host_role(uint16_t connection, passport_host_role_t role);
static void apply_language(passport_language_t language);
static void apply_theme(void);

static unsigned theme_count(void)
{
    return COMPANION_THEME_COUNT + (s_has_custom_theme ? 1U : 0U);
}

static const companion_theme_t *current_theme(void)
{
    if (s_theme_index >= COMPANION_THEME_COUNT) {
        return s_has_custom_theme ? &s_custom_theme : &companion_themes[0];
    }
    return &companion_themes[s_theme_index];
}

static void set_custom_theme(uint32_t color)
{
    passport_palette_t palette;
    passport_palette_from_color(color, &palette);
    s_custom_theme.background = palette.background;
    s_custom_theme.surface = palette.surface;
    s_custom_theme.primary = palette.primary;
    s_custom_theme.secondary = palette.secondary;
    s_custom_theme.accent = palette.accent;
    s_custom_theme.track = palette.track;
    s_custom_theme.border = palette.border;
    s_custom_theme.glow_opacity = palette.glow_opacity;
    s_custom_color = color & 0xFFFFFFU;
    s_has_custom_theme = true;
}

static const char *host_name(void)
{
    return s_host_name[0] ? s_host_name : DEFAULT_HOST_NAME;
}

static void save_ui_preferences(void)
{
    nvs_handle_t handle;
    if (nvs_open(UI_NVS_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) {
        ESP_LOGW(TAG, "界面设置无法保存");
        return;
    }
    nvs_set_u8(handle, "theme_idx", (uint8_t)s_theme_index);
    if (s_has_custom_theme) {
        nvs_set_u32(handle, "theme_rgb", s_custom_color);
    } else {
        nvs_erase_key(handle, "theme_rgb");
    }
    if (nvs_set_u8(handle, "volume", (uint8_t)atomic_load(&s_speaker_volume)) != ESP_OK
        || nvs_commit(handle) != ESP_OK) {
        ESP_LOGW(TAG, "界面设置保存失败");
    }
    nvs_close(handle);
}

static void ui_save_timer_fired(void *argument)
{
    (void)argument;
    save_ui_preferences();
}

// Runs from the LVGL task (keys and the board tick), so the flash write is
// deferred to the esp_timer task instead of blocking input handling.
static void schedule_ui_save(void)
{
    if (!s_ui_save_timer) {
        const esp_timer_create_args_t args = {
            .callback = ui_save_timer_fired,
            .name = "passport_ui_save",
        };
        if (esp_timer_create(&args, &s_ui_save_timer) != ESP_OK) return;
    }
    esp_timer_stop(s_ui_save_timer);
    esp_timer_start_once(s_ui_save_timer, UI_SAVE_DELAY_US);
}

static void load_ui_preferences(void)
{
    if (demo_radio_nvs_prepare() != ESP_OK) return;
    nvs_handle_t handle;
    if (nvs_open(UI_NVS_NAMESPACE, NVS_READONLY, &handle) != ESP_OK) return;
    uint8_t volume;
    if (nvs_get_u8(handle, "volume", &volume) == ESP_OK) {
        atomic_store(&s_speaker_volume, passport_volume_adjust(volume, 0));
    }
    uint32_t color;
    if (nvs_get_u32(handle, "theme_rgb", &color) == ESP_OK) set_custom_theme(color);
    uint8_t index;
    if (nvs_get_u8(handle, "theme_idx", &index) == ESP_OK && index < theme_count()) {
        s_theme_index = index;
    }
    nvs_close(handle);
}

static void request_feedback(feedback_cue_t cue)
{
    atomic_store(&s_feedback_cue, cue);
    wake_audio_task();
}

static void receive_voice_result(ptt_route_t route, bool success)
{
    int expected = route;
    int next = success && route == PTT_ROUTE_CONVERSATION ? WAITING_FOR_ANSWER : PTT_ROUTE_NONE;
    if (!atomic_compare_exchange_strong(&s_expected_receipt, &expected, next)) {
        if (route != PTT_ROUTE_CONVERSATION || success || expected != WAITING_FOR_ANSWER) return;
        if (!atomic_compare_exchange_strong(&s_expected_receipt, &expected, PTT_ROUTE_NONE)) return;
    }
    if (!s_page_active || !s_voice_ready || s_ptt_active || s_recording) return;
    if (route == PTT_ROUTE_LOG) atomic_store(&s_log_result, success ? 1 : -1);
    request_feedback(!success ? CUE_FAILED : route == PTT_ROUTE_LOG ? CUE_SAVED : CUE_SENT);
}

static passport_board_t board_load(uint32_t *revision)
{
    passport_board_t board;
    portENTER_CRITICAL(&s_board_lock);
    uint32_t elapsed = (uint32_t)(esp_timer_get_time() / 1000) - s_dialogue_started_ms;
    bool expired = passport_dialogue_expire(&s_board, elapsed, false);
    if (expired) s_board_revision++;
    board = s_board;
    if (revision) *revision = s_board_revision;
    portEXIT_CRITICAL(&s_board_lock);
    if (expired) {
        ESP_LOGW(TAG, "总部对话等待超时,保留蓝牙连接");
        receive_voice_result(PTT_ROUTE_CONVERSATION, false);
    }
    return board;
}

static int gatt_access(
    uint16_t connection,
    uint16_t attribute,
    struct ble_gatt_access_ctxt *context,
    void *argument
)
{
    (void)attribute;
    (void)argument;
    if (context->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return BLE_ATT_ERR_UNLIKELY;

    uint16_t length = OS_MBUF_PKTLEN(context->om);
    if (length == 0 || length > PASSPORT_BOARD_PAYLOAD_CAP) {
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }

    uint8_t payload[PASSPORT_BOARD_PAYLOAD_CAP];
    if (os_mbuf_copydata(context->om, 0, length, payload) != 0) {
        return BLE_ATT_ERR_UNLIKELY;
    }

    passport_host_role_t role;
    if (passport_host_parse_role(payload, length, &role)) {
        return handle_host_role(connection, role);
    }
    // Only the active host may change what the Passport shows.
    if (connection != s_connection) return BLE_ATT_ERR_WRITE_NOT_PERMITTED;

    if (length == 4 && payload[0] == 'R' && payload[1] == ':' && payload[3] == '\n' &&
        (payload[2] == '1' || payload[2] == '0')) {
        receive_voice_result(PTT_ROUTE_LOG, payload[2] == '1');
        ESP_LOGI(TAG, "日志保存%s", payload[2] == '1' ? "成功" : "失败");
        return 0;
    }
    if (payload[0] == 'I' || payload[0] == 'i') {
        portENTER_CRITICAL(&s_board_lock);
        bool was_synced = s_insight.synced;
        bool applied = passport_insight_apply(&s_insight, payload, length);
        bool log_ready = !was_synced && s_insight.synced;
        if (applied) s_board_revision++;
        unsigned pages = s_insight.count;
        portEXIT_CRITICAL(&s_board_lock);
        if (log_ready && s_ptt_active && s_ptt_route == PTT_ROUTE_LOG) wake_audio_task();
        if (applied) ESP_LOGI(TAG, "今日洞察同步:%u 页", pages);
        return applied ? 0 : BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }

    // The bounded parser keeps its own transactional snapshot. A second
    // board-sized local here also bloats the encrypted role-write path.
    portENTER_CRITICAL(&s_board_lock);
    passport_dialogue_status_t previous = s_board.dialogue_status;
    bool applied = passport_board_apply(&s_board, payload, length);
    passport_dialogue_status_t status = s_board.dialogue_status;
    if (applied) {
        if (status != previous) s_dialogue_started_ms = (uint32_t)(esp_timer_get_time() / 1000);
        s_board_revision++;
    }
    portEXIT_CRITICAL(&s_board_lock);
    if (status != previous) ESP_LOGI(TAG, "总部对话状态 %d -> %d", previous, status);
    if (!applied) {
        ESP_LOGW(TAG, "拒绝无效看板载荷(%u B)", (unsigned)length);
        return BLE_ATT_ERR_WRITE_NOT_PERMITTED;
    }
    // Thinking means the app has received and transcribed this turn.
    // Two consecutive short recordings can each send just S:E, without S:T.
    // The pending receipt consumes each rejection once, even on duplicate writes.
    bool explicit_error = length == 4 && memcmp(payload, "S:E\n", 4) == 0;
    if ((status != previous || explicit_error)
        && (status == PASSPORT_DIALOGUE_THINKING || status == PASSPORT_DIALOGUE_ERROR)) {
        receive_voice_result(PTT_ROUTE_CONVERSATION, status == PASSPORT_DIALOGUE_THINKING);
    } else if (status != previous && status == PASSPORT_DIALOGUE_ANSWERED) {
        int expected = WAITING_FOR_ANSWER;
        atomic_compare_exchange_strong(&s_expected_receipt, &expected, PTT_ROUTE_NONE);
    }
    // A legacy app may reuse both bonded CCCDs and never write a role line.
    if (!s_app_attached) {
        s_app_attached = true;
        update_voice_link();
    }
    return 0;
}

static void reset_speaker_reassembly(void)
{
    s_speaker_block_length = 0;
    s_speaker_block_sequence = 0;
    s_speaker_expected_chunk = 0;
    s_speaker_block_invalid = false;
}

static void wake_audio_task(void)
{
    if (s_audio_task) xTaskNotifyGive(s_audio_task);
}

static void abort_speaker_playback(void)
{
    // A new recording, a lost link or leaving the page invalidates the old turn.
    atomic_store(&s_expected_receipt, PTT_ROUTE_NONE);
    atomic_store(&s_feedback_cue, CUE_NONE);
    s_speaker_abort = true;
    s_speaker_active = false;
    s_speaker_prefill_pending = false;
    s_speaker_end_received = false;
    if (s_speaker_queue) xQueueReset(s_speaker_queue);
    reset_speaker_reassembly();
    wake_audio_task();
}

static void complete_speaker_playback(void)
{
    s_speaker_active = false;
    s_speaker_abort = false;
    s_speaker_prefill_pending = false;
    s_speaker_end_received = false;
    wake_audio_task();
    ESP_LOGI(TAG, "总部语音播放完成");
}

static int speaker_access(
    uint16_t connection,
    uint16_t attribute,
    struct ble_gatt_access_ctxt *context,
    void *argument
)
{
    (void)attribute;
    (void)argument;
    if (context->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return BLE_ATT_ERR_UNLIKELY;
    if (connection != s_connection || !s_voice_ready) return BLE_ATT_ERR_WRITE_NOT_PERMITTED;

    uint16_t length = OS_MBUF_PKTLEN(context->om);
    if (length < AUDIO_CHUNK_HEADER_BYTES || length > 252) {
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }
    uint8_t packet[252];
    if (os_mbuf_copydata(context->om, 0, length, packet) != 0) {
        return BLE_ATT_ERR_UNLIKELY;
    }

    if (packet[0] == SPEAKER_CONTROL_SEQUENCE) {
        if (packet[1] == SPEAKER_CONTROL_START) {
            if (s_ptt_active || s_recording || !s_speaker_task) return BLE_ATT_ERR_WRITE_NOT_PERMITTED;
            xQueueReset(s_speaker_queue);
            reset_speaker_reassembly();
            s_speaker_abort = false;
            portENTER_CRITICAL(&s_board_lock);
            if (s_board.dialogue_status == PASSPORT_DIALOGUE_THINKING) {
                s_board.dialogue_status = PASSPORT_DIALOGUE_ANSWERED;
                s_board_revision++;
            }
            portEXIT_CRITICAL(&s_board_lock);
            atomic_store(&s_last_speaker_tick, xTaskGetTickCount());
            s_speaker_prefill_pending = true;
            s_speaker_end_received = false;
            s_speaker_active = true;
            // Wake a sleeping consumer before block 1 so it still prefills.
            speaker_queue_item_t start = {0};
            if (xQueueSend(s_speaker_queue, &start, 0) != pdTRUE) {
                abort_speaker_playback();
                return BLE_ATT_ERR_INSUFFICIENT_RES;
            }
            return 0;
        }
        if (packet[1] == SPEAKER_CONTROL_END) {
            if (!s_speaker_active) return 0;
            s_speaker_end_received = true;
            speaker_queue_item_t item = { .end = true };
            if (!s_speaker_queue || xQueueSend(s_speaker_queue, &item, 0) != pdTRUE) {
                ESP_LOGW(TAG, "总部语音结束标记队列已满,等待播放任务收尾");
            }
            return 0;
        }
        return BLE_ATT_ERR_WRITE_NOT_PERMITTED;
    }

    if (!s_speaker_active || s_speaker_end_received || s_speaker_abort) return 0;
    atomic_store(&s_last_speaker_tick, xTaskGetTickCount());
    uint8_t sequence = packet[0];
    uint8_t marker = packet[1];
    uint8_t chunk_index = marker & AUDIO_CHUNK_INDEX_MASK;
    bool is_last = (marker & AUDIO_CHUNK_LAST) != 0;
    if (s_speaker_block_length == 0 || sequence != s_speaker_block_sequence) {
        s_speaker_block_sequence = sequence;
        s_speaker_expected_chunk = 0;
        s_speaker_block_invalid = chunk_index != 0;
        s_speaker_block_length = 0;
    }
    if (chunk_index != s_speaker_expected_chunk) s_speaker_block_invalid = true;
    size_t body_length = length - AUDIO_CHUNK_HEADER_BYTES;
    if (s_speaker_block_length + body_length > sizeof(s_speaker_block)) {
        s_speaker_block_invalid = true;
    } else if (!s_speaker_block_invalid) {
        memcpy(
            s_speaker_block + s_speaker_block_length,
            packet + AUDIO_CHUNK_HEADER_BYTES,
            body_length
        );
        s_speaker_block_length += body_length;
    }
    s_speaker_expected_chunk++;

    if (is_last) {
        bool supported_length = s_speaker_block_length == ADPCM_BLOCK_BYTES
                             || s_speaker_block_length == SPEAKER_COMPACT_BLOCK_BYTES;
        if (!s_speaker_block_invalid && supported_length) {
            speaker_queue_item_t item = {
                .end = false,
                .length = (uint16_t)s_speaker_block_length,
            };
            memcpy(item.block, s_speaker_block, s_speaker_block_length);
            if (!s_speaker_queue || xQueueSend(s_speaker_queue, &item, 0) != pdTRUE) {
                ESP_LOGW(TAG, "总部语音队列已满,丢弃音频块");
                reset_speaker_reassembly();
                return BLE_ATT_ERR_INSUFFICIENT_RES;
            }
        }
        reset_speaker_reassembly();
    }
    return 0;
}

static const struct ble_gatt_svc_def services[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &service_uuid.u,
        .characteristics = (struct ble_gatt_chr_def[]) {
            {
                .uuid = BLE_UUID16_DECLARE(CTRL_CHARACTERISTIC_UUID),
                .access_cb = gatt_access,
                .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP
                       | BLE_GATT_CHR_F_WRITE_ENC,
                .val_handle = &s_ctrl_handle,
            },
            {
                .uuid = BLE_UUID16_DECLARE(EVENT_CHARACTERISTIC_UUID),
                .access_cb = gatt_access,
                .flags = BLE_GATT_CHR_F_NOTIFY | BLE_GATT_CHR_F_NOTIFY_INDICATE_ENC,
                .val_handle = &s_event_handle,
            },
            {
                .uuid = BLE_UUID16_DECLARE(AUDIO_CHARACTERISTIC_UUID),
                .access_cb = gatt_access,
                .flags = BLE_GATT_CHR_F_NOTIFY | BLE_GATT_CHR_F_NOTIFY_INDICATE_ENC,
                .val_handle = &s_audio_handle,
            },
            {
                .uuid = BLE_UUID16_DECLARE(SPEAKER_CHARACTERISTIC_UUID),
                .access_cb = speaker_access,
                .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP
                       | BLE_GATT_CHR_F_WRITE_ENC,
                .val_handle = &s_speaker_handle,
            },
            { 0 },
        },
    },
    { 0 },
};

static bool notify_one(uint16_t handle, const void *data, size_t length)
{
    if (s_connection == BLE_HS_CONN_HANDLE_NONE) return false;
    TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(NOTIFY_RETRY_BUDGET_MS);
    for (;;) {
        struct os_mbuf *buffer = ble_hs_mbuf_from_flat(data, length);
        if (buffer) {
            int result = ble_gatts_notify_custom(s_connection, handle, buffer);
            if (result == 0) return true;
            if (result != BLE_HS_ENOMEM) return false;
        }
        if ((int32_t)(xTaskGetTickCount() - deadline) >= 0) return false;
        vTaskDelay(pdMS_TO_TICKS(2));
    }
}

static bool notify_event(const char *line)
{
    if (!line || !s_voice_ready) return false;
    size_t length = strlen(line);
    uint16_t mtu = ble_att_mtu(s_connection);
    if (mtu < 23) mtu = 23;
    size_t chunk_size = (size_t)mtu - 3;
    for (size_t offset = 0; offset < length; offset += chunk_size) {
        size_t chunk_length = length - offset;
        if (chunk_length > chunk_size) chunk_length = chunk_size;
        if (!notify_one(s_event_handle, line + offset, chunk_length)) return false;
    }
    return true;
}

static bool notify_audio(const uint8_t *block, size_t length)
{
    if (!block || length == 0 || !s_voice_ready) return false;
    uint16_t mtu = ble_att_mtu(s_connection);
    if (mtu < 23) mtu = 23;
    size_t body_capacity = (size_t)mtu - 3 - AUDIO_CHUNK_HEADER_BYTES;
    if (body_capacity > 250) body_capacity = 250;
    if (body_capacity == 0) return false;

    uint8_t packet[252];
    uint8_t sequence = s_audio_sequence++;
    size_t offset = 0;
    unsigned index = 0;
    bool complete = true;
    while (offset < length) {
        size_t body_length = length - offset;
        if (body_length > body_capacity) body_length = body_capacity;
        bool last = offset + body_length >= length;
        packet[0] = sequence;
        packet[1] = (uint8_t)((index & AUDIO_CHUNK_INDEX_MASK) | (last ? AUDIO_CHUNK_LAST : 0));
        memcpy(packet + AUDIO_CHUNK_HEADER_BYTES, block + offset, body_length);
        if (!notify_one(s_audio_handle, packet, body_length + AUDIO_CHUNK_HEADER_BYTES)) {
            complete = false;
        }
        offset += body_length;
        index++;
    }
    return complete;
}

static bool write_recording_cue_segment(
    int16_t *pcm,
    size_t capacity,
    unsigned frequency_hz,
    unsigned duration_ms
)
{
    if (!pcm || capacity == 0 || duration_ms == 0) return false;
    size_t remaining = 16000U * duration_ms / 1000U;
    unsigned period = frequency_hz ? 16000U / frequency_hz : 0;
    unsigned phase = 0;

    while (remaining > 0) {
        size_t count = remaining < capacity ? remaining : capacity;
        if (period == 0) {
            memset(pcm, 0, count * sizeof(*pcm));
        } else {
            for (size_t i = 0; i < count; i++) {
                pcm[i] = phase < period / 2U
                    ? RECORDING_CUE_AMPLITUDE
                    : -RECORDING_CUE_AMPLITUDE;
                phase++;
                if (phase >= period) phase = 0;
            }
        }
        if (bsp_audio_write(pcm, count * sizeof(*pcm)) != ESP_OK) return false;
        remaining -= count;
    }
    return true;
}

static void play_recording_start_cue(int16_t *pcm, size_t capacity)
{
    bsp_audio_set_volume((uint8_t)atomic_load(&s_speaker_volume));
    bool played = write_recording_cue_segment(pcm, capacity, 1000, 45)
               && write_recording_cue_segment(pcm, capacity, 0, 20)
               && write_recording_cue_segment(pcm, capacity, 1600, 55)
               && write_recording_cue_segment(pcm, capacity, 0, 40);
    if (!played) ESP_LOGW(TAG, "录音启动提示音播放失败");
}

static void play_feedback_cue(int16_t *pcm, feedback_cue_t cue)
{
    uint8_t volume = (uint8_t)atomic_load(&s_speaker_volume);
    if (!volume) return;
    xSemaphoreTake(s_codec_lock, portMAX_DELAY);
    if (s_page_active && (s_voice_ready == (cue != CUE_NO_HOST)) && !s_ptt_active && !s_speaker_active
        && bsp_audio_set_format(16000, 16, 1) == ESP_OK) {
        atomic_store(&s_codec_warm, true);
        bsp_audio_set_volume(volume);
        const size_t chunk = RECORDING_CUE_CHUNK_SAMPLES;
        bool failed = cue == CUE_FAILED || cue == CUE_NO_HOST;
        bool played = write_recording_cue_segment(pcm, chunk, failed ? 640 : 800, failed ? 90 : 60);
        if (played && cue != CUE_SENT && !s_ptt_active && !s_speaker_active) {
            played = write_recording_cue_segment(pcm, chunk, 0, failed ? 50 : 30)
                  && write_recording_cue_segment(pcm, chunk, failed ? 400 : 1333, failed ? 150 : 90);
        }
        if (played) played = write_recording_cue_segment(pcm, chunk, 0, 60);
        if (!played) ESP_LOGW(TAG, "提示音播放失败");
        else if (failed) ESP_LOGI(TAG, "失败提示音:%s", cue == CUE_NO_HOST ? "未连接" : "请求失败");
        else ESP_LOGI(TAG, "确认提示音:%s", cue == CUE_SAVED ? "日志已保存" : "消息已送达");
    }
    xSemaphoreGive(s_codec_lock);
}

static bool microphone_ready(void)
{
    if (!s_page_active || !s_ptt_active || s_speaker_active || !s_voice_ready) return false;
    if (s_ptt_route != PTT_ROUTE_LOG) return true;
    // Old apps send an unknown route to HQ. Wait for the first insight header
    // on this link before recording a private log, even during a reconnect.
    portENTER_CRITICAL(&s_board_lock);
    bool supported = s_insight.synced;
    portEXIT_CRITICAL(&s_board_lock);
    return supported;
}

static void audio_task(void *argument)
{
    (void)argument;
    static int16_t pcm[ADPCM_BLOCK_SAMPLES];
    static uint8_t encoded[ADPCM_BLOCK_BYTES];
    adpcm_state_t adpcm;

    for (;;) {
        if (!microphone_ready()) {
            if (s_recording) {
                s_recording = false;
                s_audio_level = 0;
#ifdef PASSPORT_M5STACK
                // Release the capture port immediately when the user lets go.
                xSemaphoreTake(s_codec_lock, portMAX_DELAY);
                bsp_audio_standby();
                xSemaphoreGive(s_codec_lock);
#endif
                atomic_store(&s_expected_receipt, s_ptt_route);
                if (!notify_event("{\"event\":\"voice.end\"}\n")) {
                    atomic_store(&s_expected_receipt, PTT_ROUTE_NONE);
                }
                ESP_LOGI(TAG, "PTT 松开,音频结束");
            }
            feedback_cue_t cue = atomic_exchange(&s_feedback_cue, CUE_NONE);
            // Let an immediate access denial replace the send tone. A new
            // recording or error notification wakes the worker without delay.
            if (cue == CUE_SENT && ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(220))
                && (atomic_load(&s_feedback_cue) != CUE_NONE || s_ptt_active)) continue;
            if (cue != CUE_NONE) play_feedback_cue(pcm, cue);
            // No microphone polling. A key, link restoration or playback
            // completion wakes us. Keep the codec warm for a quick follow-up.
            TickType_t wait = s_page_active && atomic_load(&s_codec_warm)
                ? pdMS_TO_TICKS(PASSPORT_CODEC_IDLE_MS) : portMAX_DELAY;
            if (ulTaskNotifyTake(pdTRUE, wait) == 0 && s_page_active && !s_ptt_active && !s_speaker_active) {
                xSemaphoreTake(s_codec_lock, portMAX_DELAY);
                if (s_page_active && !s_ptt_active && !s_speaker_active) {
                    bsp_audio_standby();
                    atomic_store(&s_codec_warm, false);
                }
                xSemaphoreGive(s_codec_lock);
            }
            continue;
        }

        if (!s_recording) {
            xSemaphoreTake(s_codec_lock, portMAX_DELAY);
            esp_err_t configured = bsp_audio_set_format(16000, 16, 1);
            if (configured == ESP_OK) {
                atomic_store(&s_codec_warm, true);
                play_recording_start_cue(pcm, RECORDING_CUE_CHUNK_SAMPLES);
            }
            xSemaphoreGive(s_codec_lock);
            if (configured != ESP_OK) {
                ESP_LOGE(TAG, "麦克风 16kHz 配置失败");
                s_ptt_active = false;
                continue;
            }
            if (!microphone_ready()) continue;
            adpcm_state_reset(&adpcm);
            s_audio_sequence = 0;
            if (s_conversation_open_pending) {
                notify_event("{\"event\":\"conversation.open\"}\n");
                s_conversation_open_pending = false;
            }
            const char *route = s_ptt_route == PTT_ROUTE_LOG ? "log" : "conversation";
            char event[96];
            snprintf(
                event,
                sizeof(event),
                "{\"event\":\"voice.start\",\"route\":\"%s\",\"audio\":\"ima_adpcm\"}\n",
                route
            );
            if (!notify_event(event)) {
                s_ptt_active = false;
                continue;
            }
            s_recording = true;
            s_audio_level = 8;
            ESP_LOGI(TAG, "PTT 按下,开始 16kHz ADPCM 音频,路由=%s", route);
        }

        xSemaphoreTake(s_codec_lock, portMAX_DELAY);
        esp_err_t read = bsp_audio_read(pcm, sizeof(pcm));
        xSemaphoreGive(s_codec_lock);
        if (read != ESP_OK) {
            ESP_LOGE(TAG, "麦克风读取失败");
            s_ptt_active = false;
            continue;
        }
        int32_t peak = 0;
        for (size_t i = 0; i < ADPCM_BLOCK_SAMPLES; i++) {
            int32_t sample = pcm[i];
            if (sample < 0) sample = -sample;
            if (sample > peak) peak = sample;
        }
        uint32_t level = (uint32_t)peak * 100U / 32767U;
        if (level > 100U) level = 100U;
        s_audio_level = (uint8_t)level;
        size_t encoded_length = adpcm_encode_block(
            &adpcm,
            pcm,
            ADPCM_BLOCK_SAMPLES,
            encoded,
            sizeof(encoded)
        );
        if (encoded_length != ADPCM_BLOCK_BYTES || !notify_audio(encoded, encoded_length)) {
            ESP_LOGW(TAG, "BLE 音频块发送不完整");
        }
    }
}

static void speaker_task(void *argument)
{
    (void)argument;
    static int16_t pcm[ADPCM_BLOCK_SAMPLES];
    speaker_queue_item_t item;

    for (;;) {
        if (s_speaker_prefill_pending && s_speaker_queue) {
            while (s_speaker_prefill_pending
                   && !s_speaker_abort
                   && s_page_active
                   && s_speaker_active
                   && !s_speaker_end_received
                   && uxQueueMessagesWaiting(s_speaker_queue) < SPEAKER_PREFILL_BLOCKS) {
                vTaskDelay(pdMS_TO_TICKS(5));
            }
            s_speaker_prefill_pending = false;
        }

        TickType_t wait = s_speaker_active ? pdMS_TO_TICKS(150) : portMAX_DELAY;
        if (xQueueReceive(s_speaker_queue, &item, wait) != pdTRUE) {
            if (s_speaker_active && s_speaker_end_received) {
                complete_speaker_playback();
            }
            continue;
        }
        if (item.end) {
            complete_speaker_playback();
            continue;
        }
        if (!item.length || s_speaker_abort || !s_page_active) continue;

        uint32_t sample_rate = 16000;
        size_t samples = ADPCM_BLOCK_SAMPLES;
        if (item.length == SPEAKER_COMPACT_BLOCK_BYTES) {
            sample_rate = SPEAKER_COMPACT_SAMPLE_RATE;
            samples = SPEAKER_COMPACT_BLOCK_SAMPLES;
        } else if (item.length != ADPCM_BLOCK_BYTES) {
            ESP_LOGW(TAG, "总部语音块长度无效:%u", (unsigned)item.length);
            continue;
        }

        size_t decoded = adpcm_decode_block(
            item.block,
            item.length,
            samples,
            pcm,
            ADPCM_BLOCK_SAMPLES
        );
        if (decoded != samples) {
            ESP_LOGW(TAG, "总部语音块解码失败");
            continue;
        }
        xSemaphoreTake(s_codec_lock, portMAX_DELAY);
        if (s_page_active && !s_speaker_abort && s_speaker_active && !s_ptt_active) {
            if (bsp_audio_set_format(sample_rate, 16, 1) == ESP_OK) {
                atomic_store(&s_codec_warm, true);
                bsp_audio_set_volume((uint8_t)atomic_load(&s_speaker_volume));
                if (bsp_audio_write(pcm, samples * sizeof(*pcm)) != ESP_OK) {
                    ESP_LOGW(TAG, "总部语音块播放失败");
                }
            } else {
                ESP_LOGW(TAG, "扬声器配置失败");
                abort_speaker_playback();
            }
        }
        xSemaphoreGive(s_codec_lock);
    }
}

// Recompute the desired mode on the host queue. NimBLE cannot reliably restart
// advertising in the same host event that stopped the previous advertisement.
static void schedule_advertising(uint32_t delay_ms)
{
    if (!s_page_active || !s_callouts_ready || !s_synced) return;
    ble_npl_callout_reset(&s_adv_callout, ble_npl_time_ms_to_ticks32(delay_ms));
}

static void update_advertising(struct ble_npl_event *event)
{
    (void)event;
    if (!s_page_active || !s_synced) return;
    bool connected = s_connection != BLE_HS_CONN_HANDLE_NONE;
    uint16_t interval = passport_host_adv_interval(
        connected, s_fast_adv, s_active_role, s_candidate != BLE_HS_CONN_HANDLE_NONE,
        s_takeover_paused
    );
    int result;
    if (ble_gap_adv_active()) {
        if (s_adv_interval == interval && interval) return;
        result = ble_gap_adv_stop();
        if (result && result != BLE_HS_EALREADY) goto retry;
        s_adv_interval = 0;
        if (interval) schedule_advertising(20);
        return;
    }
    if (!interval) return;
    if (!s_address_ready) {
        result = ble_hs_util_ensure_addr(0);
        if (!result) result = ble_hs_id_infer_auto(0, &s_address_type);
        if (result) goto retry;
        s_address_ready = true;
    }

    struct ble_hs_adv_fields advertisement = { 0 };
    advertisement.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    // Match service-filtered background scans without a scan response.
    advertisement.uuids16 = (ble_uuid16_t *)&service_uuid;
    advertisement.num_uuids16 = 1;
    advertisement.uuids16_is_complete = 1;
    result = ble_gap_adv_set_fields(&advertisement);
    if (result) goto retry;

    struct ble_hs_adv_fields response = { 0 };
    response.name = (const uint8_t *)DEVICE_NAME;
    response.name_len = strlen(DEVICE_NAME);
    response.name_is_complete = 1;
    result = ble_gap_adv_rsp_set_fields(&response);
    if (result) goto retry;

    struct ble_gap_adv_params parameters = {
        .conn_mode = BLE_GAP_CONN_MODE_UND,
        .disc_mode = BLE_GAP_DISC_MODE_GEN,
        .itvl_min = interval,
        .itvl_max = interval,
    };
    result = ble_gap_adv_start(
        s_address_type, NULL,
        interval == PASSPORT_ADV_FAST ? PASSPORT_FAST_WINDOW_MS : BLE_HS_FOREVER,
        &parameters, gap_event, NULL
    );
    if (result) goto retry;
    s_adv_interval = interval;
    s_adv_retry_ms = 250;
    if (!connected) s_page_state = BLE_PAGE_ADVERTISING;
    ESP_LOGI(TAG, "广播启动 interval=%u (0.625ms)", interval);
    return;

retry:
    ESP_LOGW(TAG, "广播暂不可用 rc=%d, %u ms 后重试", result, s_adv_retry_ms);
    schedule_advertising(s_adv_retry_ms);
    if (s_adv_retry_ms < 4000) s_adv_retry_ms *= 2;
}

// A new active host names itself with D:; until then show the default, not
// the previous host's name.
static void forget_host_name(void)
{
    portENTER_CRITICAL(&s_board_lock);
    if (s_board.host_name[0]) {
        s_board.host_name[0] = '\0';
        s_board_revision++;
    }
    portEXIT_CRITICAL(&s_board_lock);
}

static void schedule_link_check(uint32_t milliseconds)
{
    ble_npl_callout_reset(&s_setup_callout, ble_npl_time_ms_to_ticks32(milliseconds));
}

// The central can be starting another procedure at the same time. Keep
// the working link and retry only transient conflicts, at most twice.
static void retry_link_update(int status)
{
    if (!s_voice_ready || !s_link_attempts || s_link_attempts >= 3) return;
    if (status == BLE_HS_EBUSY || status == BLE_HS_EALREADY || status == BLE_HS_EAGAIN ||
        status == BLE_HS_HCI_ERR(BLE_ERR_LMP_COLLISION) ||
        status == BLE_HS_HCI_ERR(BLE_ERR_DIFF_TRANS_COLL)) {
        schedule_link_check(1500U * s_link_attempts);
    }
}

static void configure_link(const struct ble_gap_conn_desc *desc)
{
    const struct ble_gap_upd_params parameters = {
        .itvl_min = PASSPORT_ITVL_MIN,
        .itvl_max = PASSPORT_ITVL_MAX,
        .latency = PASSPORT_IDLE_LATENCY,
        .supervision_timeout = PASSPORT_TIMEOUT,
        .min_ce_len = 0,
        .max_ce_len = 0,
    };
    // A short supervision window can drop an otherwise fast link during
    // transient interference. Recheck the actual values before retrying.
    ESP_LOGI(TAG, "链路检查 #%u itvl=%u latency=%u timeout_ms=%u", s_link_attempts,
             desc->conn_itvl, desc->conn_latency, desc->supervision_timeout * 10u);
    if (!passport_link_needs_update(desc->conn_itvl, desc->conn_latency, desc->supervision_timeout)) return;
    int result = ble_gap_update_params(desc->conn_handle, &parameters);
    if (result) {
        ESP_LOGW(TAG, "连接参数更新未接受:%d", result);
        retry_link_update(result);
    }
}

static void announce_capabilities(void)
{
    if (!s_event_subscribed || !s_audio_subscribed) return;
    char capability[96];
    snprintf(
        capability,
        sizeof(capability),
        "{\"event\":\"speaker.config\",\"sample_rate\":%u,\"block_samples\":%u}\n",
        (unsigned)SPEAKER_COMPACT_SAMPLE_RATE,
        (unsigned)SPEAKER_COMPACT_BLOCK_SAMPLES
    );
    if (!notify_event(capability)) {
        ESP_LOGW(TAG, "扬声器压缩能力通知失败,手机将回退 16kHz");
    }
    // Apps only send the D: and K: lines after seeing this, because older
    // firmware rejects unknown board lines.
    notify_event("{\"event\":\"features\",\"host_name\":true,\"theme_color\":true,\"insight\":true}\n");
}

// An old expiry can already be queued when a different host takes over.
// Ignore it if the new link has a running timer of its own.
static void check_link(struct ble_npl_event *event)
{
    (void)event;
    if (!s_page_active || !s_synced || s_connection == BLE_HS_CONN_HANDLE_NONE ||
        ble_npl_callout_is_active(&s_setup_callout)) return;
    if (s_voice_ready) {
        // Leave PHY selection to the central and avoid overlapping pairing.
        struct ble_gap_conn_desc desc;
        if (ble_gap_conn_find(s_connection, &desc) != 0) return;
        ++s_link_attempts;
        configure_link(&desc);
        // A restored CCCD may precede CoreBluetooth's local listener. An
        // insight header (including an empty one) proves the capability arrived.
        portENTER_CRITICAL(&s_board_lock);
        bool acknowledged = s_insight.synced;
        portEXIT_CRITICAL(&s_board_lock);
        if (s_link_attempts > 1 && acknowledged) return;
        announce_capabilities();
        if (!acknowledged && s_link_attempts < 3) schedule_link_check(1500U * s_link_attempts);
        if (s_link_attempts > 1) return;
        ESP_LOGI(TAG, "语音就绪 handle=%u mtu=%u stack_min=%u", s_connection,
                 ble_att_mtu(s_connection), (unsigned)uxTaskGetStackHighWaterMark(NULL));
        return;
    }
    ESP_LOGW(TAG, "主机握手超时 handle=%u app=%d event=%d audio=%d",
             s_connection, s_app_attached, s_event_subscribed, s_audio_subscribed);
    // Retry if termination itself fails. A disconnect stops this timer.
    schedule_link_check(2000);
    ble_gap_terminate(s_connection, BLE_ERR_REM_USER_CONN_TERM);
}

static void update_voice_link(void)
{
    if (!s_page_active || s_connection == BLE_HS_CONN_HANDLE_NONE) return;
    struct ble_gap_conn_desc desc = { 0 };
    bool encrypted = ble_gap_conn_find(s_connection, &desc) == 0 && desc.sec_state.encrypted;
    bool ready = passport_host_ready(encrypted, s_app_attached, s_event_subscribed, s_audio_subscribed);
    if (ready == s_voice_ready) return;
    s_voice_ready = ready;
    if (ready && s_ptt_active) wake_audio_task();
    if (!ready) {
        s_ptt_active = false;
        abort_speaker_playback();
        schedule_link_check(PASSPORT_RESUBSCRIBE_MS);
        return;
    }
    // A bonded phone may have both CCCDs restored before the encrypted
    // role write. Return its ATT response before sending notifications,
    // leaving time for CoreBluetooth to attach its local subscriptions.
    s_link_attempts = 0;
    schedule_link_check(500);
}

static void clear_active_link(void)
{
    s_voice_ready = false;
    portENTER_CRITICAL(&s_board_lock);
    passport_dialogue_expire(&s_board, 0, true);
    s_insight.synced = false;
    s_insight.count = s_insight.index = 0;
    s_board_revision++;
    portEXIT_CRITICAL(&s_board_lock);
    s_app_attached = false;
    ble_npl_callout_stop(&s_setup_callout);
    s_ptt_active = false;
    s_conversation_open_pending = false;
    abort_speaker_playback();
    s_event_subscribed = false;
    s_audio_subscribed = false;
    s_connection = BLE_HS_CONN_HANDLE_NONE;
    s_active_role = PASSPORT_HOST_ROLE_UNKNOWN;
}

static void schedule_candidate_timeout(uint32_t milliseconds)
{
    if (!s_callouts_ready) return;
    ble_npl_callout_reset(&s_candidate_callout, ble_npl_time_ms_to_ticks32(milliseconds));
}

static void candidate_timeout(struct ble_npl_event *event)
{
    (void)event;
    if (!s_page_active || s_candidate == BLE_HS_CONN_HANDLE_NONE ||
        ble_npl_callout_is_active(&s_candidate_callout)) return;
    ESP_LOGW(TAG, "第二台主机未让出,断开(handle=%u)", s_candidate);
    schedule_candidate_timeout(2000);
    ble_gap_terminate(s_candidate, BLE_ERR_REM_USER_CONN_TERM);
}

static void takeover_resume(struct ble_npl_event *event)
{
    (void)event;
    if (!s_page_active || ble_npl_callout_is_active(&s_takeover_callout)) return;
    s_takeover_paused = false;
    schedule_advertising(20);
}

// An app that predates role lines subscribed without declaring itself; it
// would grab the Passport the old way, so refuse it and pause the invitation.
static void drop_legacy_candidate(void)
{
    uint16_t candidate = s_candidate;
    ESP_LOGW(TAG, "第二台主机未声明优先级(旧版 App),断开(handle=%u)", candidate);
    s_takeover_paused = true;
    if (s_callouts_ready) {
        ble_npl_callout_reset(
            &s_takeover_callout,
            ble_npl_time_ms_to_ticks32(LEGACY_TAKEOVER_PAUSE_MS)
        );
    }
    ble_gap_terminate(candidate, BLE_ERR_REM_USER_CONN_TERM);
}

static void promote_candidate(passport_host_role_t role)
{
    uint16_t previous = s_connection;
    // Tell the previous host why it is losing the link, so its app treats the
    // drop as a handoff rather than a failure.
    notify_event("{\"event\":\"host.yield\"}\n");
    clear_active_link();
    s_connection = s_candidate;
    s_candidate = BLE_HS_CONN_HANDLE_NONE;
    s_active_role = role;
    forget_host_name();
    s_event_subscribed = s_candidate_event_subscribed;
    s_audio_subscribed = s_candidate_audio_subscribed;
    s_candidate_event_subscribed = false;
    s_candidate_audio_subscribed = false;
    if (s_callouts_ready) ble_npl_callout_stop(&s_candidate_callout);
    s_page_state = BLE_PAGE_CONNECTED;
    ESP_LOGI(TAG, "优先主机接管(handle=%u),断开原主机(handle=%u)", s_connection, previous);

    if (previous != BLE_HS_CONN_HANDLE_NONE) {
        ble_gap_terminate(previous, BLE_ERR_REM_USER_CONN_TERM);
    }
    s_app_attached = true;
    schedule_link_check(PASSPORT_SETUP_TIMEOUT_MS);
    update_voice_link();
    schedule_advertising(20);
}

static int handle_host_role(uint16_t connection, passport_host_role_t role)
{
    if (connection == s_connection) {
        s_active_role = role;
        s_app_attached = true;
        // Relaunching the app can reuse both subscriptions on a live link.
        if (s_voice_ready) {
            s_link_attempts = 0;
            schedule_link_check(500);
        } else {
            update_voice_link();
        }
        ESP_LOGI(TAG, "当前主机声明优先级:%d", (int)role);
        schedule_advertising(20);
        return 0;
    }
    if (connection != s_candidate) return PASSPORT_HOST_BUSY_ATT_ERROR;
    if (passport_host_arbitrate(s_active_role, role) == PASSPORT_HOST_PROMOTE_CANDIDATE) {
        promote_candidate(role);
        return 0;
    }
    // Refuse with a dedicated error the app recognizes, then disconnect it if
    // it does not leave on its own.
    ESP_LOGI(TAG, "第二台主机无权接管(角色=%d),拒绝", (int)role);
    schedule_candidate_timeout(CANDIDATE_REJECT_GRACE_MS);
    return PASSPORT_HOST_BUSY_ATT_ERROR;
}

static int gap_event(struct ble_gap_event *event, void *argument)
{
    (void)argument;
    if (!s_page_active) return 0;
    switch (event->type) {
    case BLE_GAP_EVENT_ADV_COMPLETE:
        if (event->adv_complete.reason == BLE_HS_ETIMEOUT && s_adv_interval == PASSPORT_ADV_FAST) {
            s_fast_adv = false;
        }
        s_adv_interval = 0;
        schedule_advertising(20);
        break;

    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status != 0) {
            ESP_LOGW(TAG, "建连失败:%d", event->connect.status);
            schedule_advertising(100);
            break;
        }
        s_adv_interval = 0;
        ble_gattc_exchange_mtu(event->connect.conn_handle, NULL, NULL);
        if (s_connection == BLE_HS_CONN_HANDLE_NONE) {
            s_connection = event->connect.conn_handle;
            s_active_role = PASSPORT_HOST_ROLE_UNKNOWN;
            forget_host_name();
            s_page_state = BLE_PAGE_CONNECTED;
            schedule_link_check(PASSPORT_SETUP_TIMEOUT_MS);
            ESP_LOGI(TAG, "主机已连接(handle=%u)", s_connection);
        } else if (s_candidate == BLE_HS_CONN_HANDLE_NONE) {
            s_candidate = event->connect.conn_handle;
            s_candidate_event_subscribed = false;
            s_candidate_audio_subscribed = false;
            schedule_candidate_timeout(CANDIDATE_DECLARE_TIMEOUT_MS);
            ESP_LOGI(TAG, "第二台主机接入,等待声明优先级(handle=%u)", s_candidate);
        } else {
            ble_gap_terminate(event->connect.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
        }
        break;

    case BLE_GAP_EVENT_DISCONNECT: {
        uint16_t handle = event->disconnect.conn.conn_handle;
        ESP_LOGI(TAG, "连接断开(handle=%u reason=%d)", handle, event->disconnect.reason);
        if (handle == s_candidate) {
            s_candidate = BLE_HS_CONN_HANDLE_NONE;
            s_candidate_event_subscribed = false;
            s_candidate_audio_subscribed = false;
            if (s_callouts_ready) ble_npl_callout_stop(&s_candidate_callout);
            schedule_advertising(20);
            break;
        }
        // A host replaced by the preferred one: already handed over.
        if (handle != s_connection) break;

        clear_active_link();
        if (s_candidate != BLE_HS_CONN_HANDLE_NONE) {
            // The waiting host becomes the active one; it still declares its
            // role, which is then accepted as the active host's own.
            s_connection = s_candidate;
            s_candidate = BLE_HS_CONN_HANDLE_NONE;
            forget_host_name();
            s_event_subscribed = s_candidate_event_subscribed;
            s_audio_subscribed = s_candidate_audio_subscribed;
            s_candidate_event_subscribed = false;
            s_candidate_audio_subscribed = false;
            if (s_callouts_ready) ble_npl_callout_stop(&s_candidate_callout);
            s_page_state = BLE_PAGE_CONNECTED;
            schedule_link_check(PASSPORT_SETUP_TIMEOUT_MS);
        } else if (s_page_active) {
            s_fast_adv = true;
            s_page_state = BLE_PAGE_STARTING;
            schedule_advertising(20);
        }
        break;
    }

    case BLE_GAP_EVENT_CONN_UPDATE: {
        struct ble_gap_conn_desc desc;
        if (event->conn_update.conn_handle == s_connection &&
            ble_gap_conn_find(s_connection, &desc) == 0) {
            ESP_LOGI(TAG, "链路更新 status=%d itvl=%u latency=%u timeout_ms=%u",
                     event->conn_update.status, desc.conn_itvl, desc.conn_latency,
                     desc.supervision_timeout * 10u);
            retry_link_update(event->conn_update.status);
        }
        break;
    }

    case BLE_GAP_EVENT_ENC_CHANGE:
        ESP_LOGI(TAG, "加密结果 handle=%u status=%d",
                 event->enc_change.conn_handle, event->enc_change.status);
        if (event->enc_change.conn_handle == s_connection) update_voice_link();
        break;

    case BLE_GAP_EVENT_SUBSCRIBE: {
        uint16_t handle = event->subscribe.conn_handle;
        bool is_event = event->subscribe.attr_handle == s_event_handle;
        bool is_audio = event->subscribe.attr_handle == s_audio_handle;
        if (!is_event && !is_audio) break;
        if (handle == s_candidate) {
            if (event->subscribe.reason == BLE_GAP_SUBSCRIBE_REASON_WRITE
                && event->subscribe.cur_notify) {
                drop_legacy_candidate();
                break;
            }
            // Bonded hosts get their subscriptions restored on encryption;
            // keep them in case this host is promoted.
            if (is_event) s_candidate_event_subscribed = event->subscribe.cur_notify;
            if (is_audio) s_candidate_audio_subscribed = event->subscribe.cur_notify;
            break;
        }
        if (handle != s_connection) break;
        if (event->subscribe.reason == BLE_GAP_SUBSCRIBE_REASON_WRITE && event->subscribe.cur_notify) {
            s_app_attached = true;
        }
        if (is_event) {
            s_event_subscribed = event->subscribe.cur_notify;
        } else if (is_audio) {
            s_audio_subscribed = event->subscribe.cur_notify;
        }
        ESP_LOGI(
            TAG,
            "订阅状态:event=%d audio=%d mtu=%u",
            s_event_subscribed,
            s_audio_subscribed,
            ble_att_mtu(s_connection)
        );
        update_voice_link();
        break;
    }

    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        // The iPhone can forget its system bond while the Passport still has
        // the old keys in NVS. Remove only that peer's stale bond and continue
        // this pairing attempt instead of entering a connect/fail retry loop.
        struct ble_gap_conn_desc descriptor;
        int result = ble_gap_conn_find(event->repeat_pairing.conn_handle, &descriptor);
        if (result != 0) {
            ESP_LOGE(TAG, "无法读取重复配对连接:%d", result);
            return BLE_GAP_REPEAT_PAIRING_IGNORE;
        }
        result = ble_store_util_delete_peer(&descriptor.peer_id_addr);
        if (result != 0) {
            ESP_LOGE(TAG, "无法清除失效配对:%d", result);
            return BLE_GAP_REPEAT_PAIRING_IGNORE;
        }
        ESP_LOGW(TAG, "主机配对已失效,已清除旧密钥并重新配对");
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    }

    default:
        break;
    }
    return 0;
}

static void reset_links(void)
{
    s_synced = false;
    s_address_ready = false;
    s_adv_interval = 0;
    ble_npl_callout_stop(&s_adv_callout);
    ble_npl_callout_stop(&s_candidate_callout);
    ble_npl_callout_stop(&s_takeover_callout);
    clear_active_link();
    s_candidate = BLE_HS_CONN_HANDLE_NONE;
    s_candidate_event_subscribed = false;
    s_candidate_audio_subscribed = false;
    s_takeover_paused = false;
}

static void on_reset(int reason)
{
    ESP_LOGW(TAG, "NimBLE 重置:%d", reason);
    reset_links();
    s_page_state = BLE_PAGE_STARTING;
}

static void on_sync(void)
{
    s_synced = true;
    s_fast_adv = true;
    s_adv_retry_ms = 250;
    schedule_advertising(20);
}

static void host_task(void *argument)
{
    (void)argument;
    nimble_port_run();
    if (s_host_stopped) xSemaphoreGive(s_host_stopped);
    nimble_port_freertos_deinit();
}

static void release_ble_resources(void)
{
    ble_npl_callout_deinit(&s_candidate_callout);
    ble_npl_callout_deinit(&s_takeover_callout);
    ble_npl_callout_deinit(&s_adv_callout);
    ble_npl_callout_deinit(&s_setup_callout);
    s_callouts_ready = false;
    nimble_port_deinit();
    s_initialized = false;
    if (s_host_stopped) vSemaphoreDelete(s_host_stopped);
    s_host_stopped = NULL;
}

static esp_err_t ble_start(void)
{
    if (s_initialized) return ESP_ERR_INVALID_STATE;
    s_page_state = BLE_PAGE_STARTING;
    esp_err_t error = demo_radio_nvs_prepare();
    if (error != ESP_OK) return error;
    error = nimble_port_init();
    if (error != ESP_OK) return error;

    s_initialized = true;
    // Callouts run on the host task's event queue, alongside GAP and GATT
    // callbacks, so the arbitration state needs no extra locking.
    struct ble_npl_eventq *queue = nimble_port_get_dflt_eventq();
    s_host_stopped = xSemaphoreCreateBinary();
    if (!s_host_stopped ||
        ble_npl_callout_init(&s_candidate_callout, queue, candidate_timeout, NULL) ||
        ble_npl_callout_init(&s_takeover_callout, queue, takeover_resume, NULL) ||
        ble_npl_callout_init(&s_adv_callout, queue, update_advertising, NULL) ||
        ble_npl_callout_init(&s_setup_callout, queue, check_link, NULL)) {
        release_ble_resources();
        return ESP_ERR_NO_MEM;
    }
    s_callouts_ready = true;

    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_sc = 1;
    // iOS reconnects from a private address that changes after Bluetooth is
    // toggled and roughly every 15 minutes. Exchanging identity keys lets the
    // controller resolve it to the bonded iPhone; without them the Passport
    // sees a new peer, the bond lookup fails, and iOS asks to pair again.
    ble_hs_cfg.sm_our_key_dist |= BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist |= BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_svc_gap_init();
    ble_svc_gatt_init();
    ble_svc_gap_device_name_set(DEVICE_NAME);
    int result = ble_gatts_count_cfg(services);
    if (result == 0) result = ble_gatts_add_svcs(services);
    if (result != 0) {
        s_error = result;
        s_page_state = BLE_PAGE_FAILED;
        release_ble_resources();
        return ESP_FAIL;
    }
    ble_store_config_init();
    nimble_port_freertos_init(host_task);
    return ESP_OK;
}

static void ble_stop(void)
{
    if (!s_initialized) return;
    s_ptt_active = false;
    abort_speaker_playback();
    ble_gap_adv_stop();
    if (s_callouts_ready) {
        ble_npl_callout_stop(&s_candidate_callout);
        ble_npl_callout_stop(&s_takeover_callout);
        ble_npl_callout_stop(&s_adv_callout);
        ble_npl_callout_stop(&s_setup_callout);
    }
    int result = nimble_port_stop();
    if (result == 0) {
        xSemaphoreTake(s_host_stopped, portMAX_DELAY);
        reset_links();
        release_ble_resources();
    } else {
        ESP_LOGE(TAG, "NimBLE 停止失败:%d", result);
    }
    s_page_state = BLE_PAGE_OFF;
}

static void render_board(const passport_board_t *board)
{
    const companion_copy_t *copy = copy_for_language(board->language);
    const char *goals[] = { board->week_goal, board->month_goal, board->year_goal };
    const companion_theme_t *theme = current_theme();

    lv_label_set_text_fmt(s_goal_caption, GOAL_KEY " %s", copy->goal_labels[s_scope_index]);
    lv_label_set_text(
        s_goal_label,
        goals[s_scope_index][0] ? goals[s_scope_index] : copy->goal_placeholders[s_scope_index]
    );
#ifdef PASSPORT_M5STACK
    if (s_ring) lv_arc_set_value(s_ring, board->progress);
#endif
    lv_bar_set_value(s_progress_bar, board->progress, LV_ANIM_ON);
    lv_label_set_text_fmt(s_progress_label, "%u%%", board->progress);

    char page[PASSPORT_INSIGHT_PAGE_BYTES + 1] = {0};
    portENTER_CRITICAL(&s_board_lock);
    unsigned count = s_insight.count;
    unsigned index = s_insight.index;
    if (count) memcpy(page, s_insight.pages[index], sizeof(page));
    portEXIT_CRITICAL(&s_board_lock);
    if (count > 1) {
        lv_label_set_text_fmt(s_insight_caption, LOG_KEY " %s  %u/%u", copy->insight_title, index + 1, count);
    } else {
        lv_label_set_text_fmt(s_insight_caption, LOG_KEY " %s", copy->insight_title);
    }
    const char *text = count ? page : copy->wait_insight;
#ifdef PASSPORT_M5STACK
    if (!count && !s_voice_ready) text = copy->voice_enable_hint;
#endif
    if (strcmp(lv_label_get_text(s_insight_label), text) != 0) lv_label_set_text(s_insight_label, text);
    lv_obj_set_style_text_color(s_insight_label, lv_color_hex(count ? theme->primary : theme->secondary), 0);
}

static void scroll_chat_answer_to_bottom(lv_anim_enable_t anim)
{
    lv_obj_update_layout(s_chat_answer_view);
    lv_obj_scroll_to_y(s_chat_answer_view, LV_COORD_MAX, anim);
}

static void set_chat_answer_height(int32_t height)
{
    if (lv_obj_get_height(s_chat_answer_view) == height) return;
    lv_obj_set_height(s_chat_answer_view, height);
    scroll_chat_answer_to_bottom(LV_ANIM_OFF);
}

static void render_chat_text(const passport_board_t *board)
{
    const companion_copy_t *copy = copy_for_language(board->language);
    lv_label_set_text_fmt(
        s_chat_user_name_label,
        "%s >",
        board->user_name[0] ? board->user_name : copy->user_fallback
    );
    lv_label_set_text(
        s_chat_user_label,
        board->dialogue_user[0] ? board->dialogue_user : ""
    );
    const char *answer = board->dialogue_answer[0] ? board->dialogue_answer : "";
    if (strcmp(lv_label_get_text(s_chat_answer_label), answer) != 0) {
        lv_label_set_text(s_chat_answer_label, answer);
        scroll_chat_answer_to_bottom(
            s_companion_page == COMPANION_PAGE_CONVERSATION ? LV_ANIM_ON : LV_ANIM_OFF
        );
    }
}

static void render_chat_status(const passport_board_t *board)
{
    const companion_copy_t *copy = copy_for_language(board->language);
    const char *status = copy->chat_hold;
    if (s_speaker_active) {
        status = copy->chat_hq_speaking;
    } else {
        switch (board->dialogue_status) {
        case PASSPORT_DIALOGUE_TRANSCRIBING:
            status = copy->chat_transcribing;
            break;
        case PASSPORT_DIALOGUE_THINKING:
            status = copy->chat_hq_typing;
            break;
        case PASSPORT_DIALOGUE_ANSWERED:
            status = copy->chat_continue;
            break;
        case PASSPORT_DIALOGUE_ERROR:
            status = s_voice_ready ? copy->chat_continue : copy->chat_disconnected;
            break;
        default:
            break;
        }
    }
    // Only the cursor blinks. Keep one stable buffer instead of reallocating
    // all chat labels every 100 ms while the text and the speaker are idle.
    static char text[64];
    char cursor = ((xTaskGetTickCount() / pdMS_TO_TICKS(450)) & 1U) ? '_' : ' ';
    static const char *last_status;
    static char last_cursor;
    if (lv_label_get_text(s_chat_status_label) == text &&
        status == last_status && cursor == last_cursor) return;
    last_status = status;
    last_cursor = cursor;
    snprintf(text, sizeof(text), "%s%c", status, cursor);
    lv_label_set_text_static(s_chat_status_label, text);
}

static bool companion_connected(void)
{
    return s_voice_ready;
}

static void render_connection_signal(void)
{
    const int8_t connected = companion_connected() ? 1 : 0;
    if (connected == s_rendered_connection_signal) return;

    const companion_theme_t *theme = current_theme();
    const uint32_t color = connected ? theme->accent : theme->track;
    for (unsigned i = 0; i < CONNECTION_SIGNAL_BAR_COUNT; i++) {
        lv_obj_set_style_bg_color(s_connection_signal_bars[i], lv_color_hex(color), 0);
    }
    s_rendered_connection_signal = connected;
#ifdef PASSPORT_M5STACK
    s_rendered_revision = UINT32_MAX;
#endif
}

static void render_settings(void)
{
    const companion_copy_t *copy = copy_for_language(s_ui_language);
    lv_label_set_text_fmt(
        s_settings_theme_label,
        "[%s]  %u/%u",
        s_theme_index >= COMPANION_THEME_COUNT
            ? copy->custom_theme_name
            : copy->theme_names[s_theme_index],
        s_theme_index + 1,
        theme_count()
    );
    unsigned volume = atomic_load(&s_speaker_volume);
    lv_label_set_text_fmt(s_settings_volume_label, "%u%%", volume);
    lv_bar_set_value(s_settings_volume_bar, (int32_t)volume, LV_ANIM_OFF);
    if (companion_connected()) {
        lv_label_set_text_fmt(s_settings_ble_label, copy->connected_host, host_name());
    } else {
        lv_label_set_text(s_settings_ble_label, copy->waiting_host);
    }
}

static void show_companion_page(companion_page_t page)
{
    s_companion_page = page;
#ifdef PASSPORT_M5STACK
    update_controls();
#endif
    if (page == COMPANION_PAGE_SETTINGS) {
        lv_obj_add_flag(s_header_box, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_remove_flag(s_header_box, LV_OBJ_FLAG_HIDDEN);
    }
    if (page == COMPANION_PAGE_DASHBOARD) {
        lv_obj_remove_flag(s_goal_card, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(s_insight_card, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_chat_card, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_settings_card, LV_OBJ_FLAG_HIDDEN);
    } else if (page == COMPANION_PAGE_CONVERSATION) {
        lv_obj_add_flag(s_goal_card, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_insight_card, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(s_chat_card, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_settings_card, LV_OBJ_FLAG_HIDDEN);
        passport_board_t board = board_load(NULL);
        render_chat_text(&board);
        render_chat_status(&board);
        scroll_chat_answer_to_bottom(LV_ANIM_OFF);
    } else {
        lv_obj_add_flag(s_goal_card, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_insight_card, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_chat_card, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(s_settings_card, LV_OBJ_FLAG_HIDDEN);
        render_settings();
    }
}

static bool voice_feedback_active(uint32_t now)
{
    return s_voice_feedback_until != 0 && (int32_t)(s_voice_feedback_until - now) > 0;
}

static void render_voice_panel(uint32_t now)
{
    const companion_copy_t *copy = copy_for_language(s_ui_language);
    int result = atomic_exchange(&s_log_result, 0);
    if (result && s_ptt_route == PTT_ROUTE_LOG && !s_ptt_active && !s_recording) {
        s_visible_log_result = result;
        s_voice_feedback_until = now + pdMS_TO_TICKS(VOICE_FEEDBACK_MS);
    }
    bool feedback = voice_feedback_active(now);
    bool visible = s_companion_page != COMPANION_PAGE_SETTINGS
                && (s_ptt_active || s_recording || feedback);
#ifdef PASSPORT_M5STACK
    // Reserve the full middle of the face while recording. Keep the original
    // page and its scroll position underneath, with no half-visible text.
    lv_obj_set_flag(s_goal_card, LV_OBJ_FLAG_HIDDEN, visible || s_companion_page != COMPANION_PAGE_DASHBOARD);
    lv_obj_set_flag(s_insight_card, LV_OBJ_FLAG_HIDDEN, visible || s_companion_page != COMPANION_PAGE_DASHBOARD);
    lv_obj_set_flag(s_chat_card, LV_OBJ_FLAG_HIDDEN, visible || s_companion_page != COMPANION_PAGE_CONVERSATION);
#endif
    if (!visible) {
        lv_obj_add_flag(s_voice_panel, LV_OBJ_FLAG_HIDDEN);
        if (s_companion_page == COMPANION_PAGE_CONVERSATION) {
            set_chat_answer_height(CHAT_ANSWER_HEIGHT);
            lv_obj_remove_flag(s_chat_status_label, LV_OBJ_FLAG_HIDDEN);
        }
        return;
    }

    const companion_theme_t *theme = current_theme();
#ifdef PASSPORT_M5STACK
    bool inline_conversation = false;
#else
    bool inline_conversation = s_companion_page == COMPANION_PAGE_CONVERSATION
                            && s_ptt_route == PTT_ROUTE_CONVERSATION;
#endif
    lv_obj_remove_flag(s_voice_panel, LV_OBJ_FLAG_HIDDEN);
    if (inline_conversation) {
        set_chat_answer_height(CHAT_ANSWER_RECORDING_HEIGHT);
        lv_obj_add_flag(s_chat_status_label, LV_OBJ_FLAG_HIDDEN);
        // The original portrait display leaves a recording lane below the reply.
        lv_obj_set_pos(s_voice_panel, 48, 245);
        lv_obj_set_size(s_voice_panel, 176, 65);
        lv_obj_set_style_bg_opa(s_voice_panel, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(s_voice_panel, 0, 0);
        lv_obj_set_style_shadow_width(s_voice_panel, 0, 0);
        lv_obj_set_pos(s_voice_title, 0, 0);
        lv_obj_set_size(s_voice_title, 176, 20);
        lv_obj_set_style_text_align(s_voice_title, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_pos(s_voice_hint, 0, 47);
        lv_obj_set_size(s_voice_hint, 176, 18);
        lv_obj_set_style_text_align(s_voice_hint, LV_TEXT_ALIGN_RIGHT, 0);
    } else {
        if (s_companion_page == COMPANION_PAGE_CONVERSATION) {
            set_chat_answer_height(CHAT_ANSWER_HEIGHT);
        }
#ifdef PASSPORT_M5STACK
        lv_obj_set_pos(s_voice_panel, 52, s_round ? 88 : 54);
#else
        lv_obj_set_pos(s_voice_panel, 12, 176);
#endif
        lv_obj_set_size(s_voice_panel, 216, 128);
        lv_obj_set_style_bg_color(s_voice_panel, lv_color_hex(theme->surface), 0);
        lv_obj_set_style_bg_opa(s_voice_panel, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(s_voice_panel, lv_color_hex(theme->border), 0);
        lv_obj_set_style_border_width(s_voice_panel, 1, 0);
        lv_obj_set_style_shadow_color(s_voice_panel, lv_color_hex(theme->accent), 0);
        lv_obj_set_style_shadow_width(s_voice_panel, theme->glow_opacity ? 5 : 0, 0);
        lv_obj_set_style_shadow_opa(s_voice_panel, theme->glow_opacity, 0);
        lv_obj_set_pos(s_voice_title, 10, 8);
        lv_obj_set_size(s_voice_title, 194, 26);
#ifdef PASSPORT_M5STACK
        lv_obj_set_style_text_align(s_voice_title, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(s_voice_hint, 7, 87);
        lv_obj_set_size(s_voice_hint, 200, 39);
        lv_obj_set_style_text_align(s_voice_hint, LV_TEXT_ALIGN_CENTER, 0);
        if (s_round) {
            lv_obj_set_style_border_width(s_voice_panel, 0, 0);
            lv_obj_set_style_bg_opa(s_voice_panel, LV_OPA_TRANSP, 0);
            lv_obj_set_style_shadow_width(s_voice_panel, 0, 0);
        }
#else
        lv_obj_set_style_text_align(s_voice_title, LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_set_pos(s_voice_hint, 10, 100);
        lv_obj_set_size(s_voice_hint, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_style_text_align(s_voice_hint, LV_TEXT_ALIGN_LEFT, 0);
#endif
    }
    bool routes_to_log = s_ptt_route == PTT_ROUTE_LOG;
    if (s_recording) {
        lv_label_set_text(s_voice_title, routes_to_log ? copy->voice_log_recording : copy->voice_recording);
        if (routes_to_log) {
            lv_label_set_text(s_voice_hint, copy->voice_release_log);
        } else {
            lv_label_set_text(s_voice_hint, copy->voice_release_send);
        }
        lv_obj_set_style_text_color(s_voice_title, lv_color_hex(theme->accent), 0);
    } else if (s_ptt_active) {
        lv_label_set_text(s_voice_title, inline_conversation ? copy->voice_connecting : copy->voice_wait_phone);
        lv_label_set_text(s_voice_hint, inline_conversation ? copy->voice_release_cancel : copy->voice_phone_linking);
        lv_obj_set_style_text_color(s_voice_title, lv_color_hex(theme->primary), 0);
    } else if (routes_to_log && s_visible_log_result) {
        lv_label_set_text(s_voice_title, s_visible_log_result > 0 ? copy->log_saved : copy->log_retry);
        lv_label_set_text(s_voice_hint, "");
    } else if (s_voice_feedback_sent) {
        lv_label_set_text(s_voice_title, routes_to_log ? copy->voice_log_sent : copy->voice_transcribing);
        if (routes_to_log) {
            lv_label_set_text(s_voice_hint, copy->voice_log_transcribing);
        } else {
            lv_label_set_text(s_voice_hint, "");
        }
        lv_obj_set_style_text_color(s_voice_title, lv_color_hex(theme->accent), 0);
    } else {
        lv_label_set_text(s_voice_title, inline_conversation ? copy->voice_no_host : (s_voice_ready ? copy->voice_wait_phone : copy->voice_no_phone));
        lv_label_set_text(s_voice_hint, inline_conversation ? "" : (s_voice_ready ? copy->voice_log_transcribing : copy->voice_enable_hint));
        lv_obj_set_style_text_color(s_voice_title, lv_color_hex(theme->accent), 0);
    }

    uint8_t level = s_recording ? s_audio_level : (s_ptt_active ? 18 : 8);
    if (level < 8) level = 8;
    // In conversation mode the title, waveform and release hint occupy three
    // separate vertical bands, even when the waveform reaches full height.
    int bar_baseline = inline_conversation ? 43 : 78;
    int max_bar_height = inline_conversation ? 20 : 46;
    for (unsigned i = 0; i < VOICE_BAR_COUNT; i++) {
        unsigned pulse = (s_voice_anim_frame * 13U + i * 23U) % 37U;
        int height = 5 + (int)level * (45 + (int)pulse) / 190;
        if (height > max_bar_height) height = max_bar_height;
        lv_obj_set_x(s_voice_bars[i], inline_conversation ? 20 + (int)i * 20 : 13 + (int)i * 27);
        lv_obj_set_y(s_voice_bars[i], bar_baseline - height);
        lv_obj_set_height(s_voice_bars[i], height);
    }
    s_voice_anim_frame++;
}

// Follow a color the app pushed. Only a change switches the skin, so a
// preset the user picked on the device survives the app resending its color
// on every connection.
static void apply_board_theme_color(const passport_board_t *board)
{
    switch (board->theme_color_state) {
    case PASSPORT_THEME_COLOR_UNSET:
        return;
    case PASSPORT_THEME_COLOR_NONE:
        if (!s_has_custom_theme) return;
        s_has_custom_theme = false;
        if (s_theme_index >= COMPANION_THEME_COUNT) s_theme_index = 0;
        break;
    case PASSPORT_THEME_COLOR_CUSTOM:
        if (s_has_custom_theme && s_custom_color == (board->theme_color & 0xFFFFFFU)) return;
        set_custom_theme(board->theme_color);
        s_theme_index = COMPANION_THEME_COUNT;
        break;
    }
    apply_theme();
    schedule_ui_save();
}

// Called only by LVGL or a key handler holding the LVGL lock. A key
// both wakes the screen and performs its normal action, including long PTT.
static void update_backlight(uint32_t now, bool active)
{
    if (active) s_last_activity = now;
    else if (!s_backlight) return;
    unsigned level = passport_backlight(pdTICKS_TO_MS(now - s_last_activity));
    if (level == s_backlight) return;
#ifdef CONFIG_PM_ENABLE
    if (s_interactive_lock) {
        if (level == 100) esp_pm_lock_acquire(s_interactive_lock);
        else if (s_backlight == 100) esp_pm_lock_release(s_interactive_lock);
    }
#endif
    s_backlight = level;
    bsp_display_backlight(level);
    ESP_LOGI(TAG, "背光 %u%%", level);
}

static void tick(lv_timer_t *timer)
{
    (void)timer;
#ifdef PASSPORT_M5STACK
    static uint32_t last_battery_ms;
    if (!last_battery_ms || lv_tick_elaps(last_battery_ms) >= 60000) {
        last_battery_ms = lv_tick_get();
        int soc = bsp_battery_soc();
        if (soc >= 0 && soc <= 100) lv_label_set_text_fmt(s_battery_label, "%d%%", soc);
        else lv_label_set_text(s_battery_label, "");
    }
#endif
    uint32_t revision;
    passport_board_t board = board_load(&revision);
    if (board.language != s_ui_language) {
        apply_language(board.language);
    }
    memcpy(s_host_name, board.host_name, sizeof(s_host_name));
    apply_board_theme_color(&board);
    uint32_t now = (uint32_t)xTaskGetTickCount();
    if (passport_host_warn(&s_host_warning, pdTICKS_TO_MS(now), s_voice_ready, false)) {
        request_feedback(CUE_NO_HOST);
    }
    if (s_speaker_active && !s_speaker_end_received &&
        (int32_t)(now - atomic_load(&s_last_speaker_tick)) >= (int32_t)pdMS_TO_TICKS(PASSPORT_SPEAKER_STALL_MS)) {
        ESP_LOGW(TAG, "播放数据超时,恢复待机");
        abort_speaker_playback();
    }
    render_voice_panel(now);
    bool active = s_ptt_active || s_recording || s_speaker_active || voice_feedback_active(now)
               || board.dialogue_status == PASSPORT_DIALOGUE_TRANSCRIBING
               || board.dialogue_status == PASSPORT_DIALOGUE_THINKING;
    update_backlight(now, active);
    render_connection_signal();

    if (s_companion_page == COMPANION_PAGE_SETTINGS) render_settings();
    if (revision == s_rendered_revision) {
        if (s_companion_page == COMPANION_PAGE_CONVERSATION) render_chat_status(&board);
        return;
    }
    s_rendered_revision = revision;
    render_board(&board);
    render_chat_text(&board);
    render_chat_status(&board);
}

static lv_obj_t *make_terminal_box(lv_obj_t *parent, int x, int y, int width, int height)
{
    lv_obj_t *box = lv_obj_create(parent);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, width, height);
    lv_obj_set_style_radius(box, 0, 0);
    lv_obj_set_style_border_width(box, 1, 0);
    lv_obj_set_style_pad_all(box, 0, 0);
    return box;
}

static lv_obj_t *make_terminal_label(lv_obj_t *parent, const char *text, int x, int y)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_style_text_font(label, &lv_font_terminal_extra_16, 0);
    lv_label_set_text(label, text);
    return label;
}

static lv_obj_t *make_value_label(lv_obj_t *parent, int x, int y, int width, int height)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_size(label, width, height);
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(label, &lv_font_terminal_extra_16, 0);
    lv_obj_set_style_text_line_space(label, 3, 0);
    return label;
}

#ifdef PASSPORT_M5STACK
static void place(lv_obj_t *obj, int x, int y, int w, int h)
{
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
}

static void touch_text(lv_obj_t *label, int x, int y, int w, int h)
{
    place(label, x, y, w, h);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
}

static void update_controls(void)
{
    static const char *const titles[][4] = {
        [PASSPORT_LANGUAGE_ZH_HANS] = {"A 按住说", "B 按住记", "设置", "返回"},
        [PASSPORT_LANGUAGE_ZH_HANT] = {"A 長按說", "B 長按記", "設定", "返回"},
        [PASSPORT_LANGUAGE_EN] = {"Hold A\nTalk", "Hold B\nLog", "Settings", "Back"},
        [PASSPORT_LANGUAGE_ES] = {"Mantén A\nHablar", "Mantén B\nDiario", "Ajustes", "Volver"},
        [PASSPORT_LANGUAGE_FR] = {"Tenir A\nParler", "Tenir B\nNote", "Réglages", "Retour"},
        [PASSPORT_LANGUAGE_DE] = {"A halten\nReden", "B halten\nNotiz", "Optionen", "Zurück"},
        [PASSPORT_LANGUAGE_KO] = {"A 길게\n대화", "B 길게\n기록", "설정", "돌아가기"},
        [PASSPORT_LANGUAGE_JA] = {"A 長押し\n会話", "B 長押し\n記録", "設定", "戻る"},
    };
    const char *const *labels = titles[s_ui_language];
    bool settings = s_companion_page == COMPANION_PAGE_SETTINGS;
    lv_label_set_text(s_control_labels[0], settings ? "+" : labels[0]);
    lv_label_set_text(s_control_labels[1], settings ? "-" : labels[1]);
    lv_label_set_text(s_control_labels[2], labels[settings ? 3 : 2]);
    if (s_ring) lv_obj_set_flag(s_ring, LV_OBJ_FLAG_HIDDEN, s_companion_page != COMPANION_PAGE_DASHBOARD);
}

// Reflow the existing terminal objects. The narrow ends of the watch carry
// the brand and settings, leaving the widest chords for the actual content.
static void layout_touch_screen(lv_obj_t *version)
{
    s_round = lv_display_get_vertical_resolution(NULL) == 320;
    const bool r = s_round;
    if (r) {
        s_ring = lv_arc_create(s_screen);
        place(s_ring, 4, 4, 312, 312);
        lv_obj_remove_style(s_ring, NULL, LV_PART_KNOB);
        lv_obj_remove_flag(s_ring, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_pad_all(s_ring, 0, 0);
        lv_obj_set_style_arc_width(s_ring, 5, LV_PART_MAIN);
        lv_obj_set_style_arc_width(s_ring, 5, LV_PART_INDICATOR);
        lv_arc_set_rotation(s_ring, 118);
        lv_arc_set_bg_angles(s_ring, 0, 304);
        lv_arc_set_range(s_ring, 0, 100);
        lv_arc_set_value(s_ring, 0);
        lv_obj_add_flag(s_progress_bar, LV_OBJ_FLAG_HIDDEN);
    }
    place(s_header_box, r ? 71 : 6, r ? 32 : 2, r ? 178 : 308, 21);
    touch_text(s_brand_label, r ? 25 : 0, 1, 116, 20);
    lv_label_set_long_mode(s_brand_label, LV_LABEL_LONG_MODE_SCROLL);
    if (r) lv_obj_add_flag(s_status_label, LV_OBJ_FLAG_HIDDEN);
    else touch_text(s_status_label, 117, 1, 119, 20);
    for (unsigned i = 0; i < CONNECTION_SIGNAL_BAR_COUNT; ++i) {
        lv_obj_set_x(s_connection_signal_bars[i], (r ? 2 : 240) + i * 6);
    }
    s_battery_label = make_terminal_label(s_header_box, "", 0, 0);
    place(s_battery_label, r ? 139 : 268, 3, 38, 18);
    lv_obj_set_style_text_font(s_battery_label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_align(s_battery_label, LV_TEXT_ALIGN_RIGHT, 0);

    place(s_goal_card, r ? 40 : 6, r ? 53 : 28, r ? 240 : 308, r ? 67 : 68);
    touch_text(s_goal_caption, r ? 15 : 4, 1, r ? 149 : 234, 20);
    lv_label_set_long_mode(s_goal_caption, LV_LABEL_LONG_MODE_SCROLL);
    touch_text(s_progress_label, r ? 164 : 240, 0, 62, 24);
    lv_obj_set_style_text_font(s_progress_label, &lv_font_montserrat_20, 0);
    touch_text(s_goal_label, r ? 4 : 6, 24, r ? 232 : 294, 40);
    if (!r) {
        place(s_progress_bar, 6, 61, 294, 4);
        lv_obj_set_style_text_line_space(s_goal_label, 1, 0);
    }
    lv_obj_add_flag(s_nav_label, LV_OBJ_FLAG_HIDDEN);

    place(s_insight_card, r ? 39 : 6, r ? 124 : 99, r ? 242 : 308, r ? 108 : 93);
    touch_text(s_insight_caption, 3, 2, r ? 236 : 300, 20);
    touch_text(s_insight_label, 4, 26, r ? 234 : 298, r ? 80 : 64);
    lv_obj_set_style_text_line_space(s_insight_label, 2, 0);
    lv_obj_add_flag(s_footer_label, LV_OBJ_FLAG_HIDDEN);

    place(s_chat_card, r ? 39 : 8, r ? 53 : 26, r ? 242 : 304, r ? 180 : 167);
    int width = r ? 232 : 296;
    place(s_chat_user_name_label, 4, 1, width - (r ? 24 : 0), 20);
    place(s_chat_user_label, 4, 22, width, 38);
    lv_label_set_long_mode(s_chat_user_label, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_pos(s_chat_hq_name_label, 4, 63);
    place(s_chat_answer_view, 4, 84, width, r ? 70 : 60);
    lv_obj_set_width(s_chat_answer_label, width);
    place(s_chat_status_label, 4, r ? 157 : 146, width, 20);
    lv_obj_set_style_text_align(s_chat_status_label, LV_TEXT_ALIGN_CENTER, 0);

    place(s_settings_card, 0, 0, 320, r ? 320 : 240);
    touch_text(s_settings_title_label, 70, r ? 29 : 5, 180, 20);
    lv_obj_add_flag(s_settings_connection_title_label, LV_OBJ_FLAG_HIDDEN);
    touch_text(s_settings_ble_label, 49, r ? 60 : 33, 222, 20);
    lv_obj_add_flag(s_settings_firmware_title_label, LV_OBJ_FLAG_HIDDEN);
    touch_text(version, 49, r ? 88 : 59, 222, 20);
    passport_rect_t theme = passport_control(r, TOUCH_THEME);
    touch_text(s_settings_theme_title_label, theme.x, theme.y, theme.w, 19);
    touch_text(s_settings_theme_label, theme.x, theme.y + 20, theme.w, 20);
    lv_obj_set_style_text_decor(s_settings_theme_label, LV_TEXT_DECOR_UNDERLINE, 0);
    lv_obj_set_pos(s_settings_volume_title_label, 51, r ? 181 : 141);
    place(s_settings_volume_label, 202, r ? 181 : 141, 65, 20);
    place(s_settings_volume_bar, 51, r ? 209 : 169, 216, 7);
    lv_obj_add_flag(s_settings_controls_label, LV_OBJ_FLAG_HIDDEN);

    for (int i = 0; i < 3; ++i) {
        passport_rect_t b = passport_control(r, (passport_key_t)(TOUCH_A + i));
        s_controls[i] = make_terminal_box(s_screen, b.x, b.y, b.w, b.h);
        lv_obj_set_style_radius(s_controls[i], r ? 14 : 4, 0);
        s_control_labels[i] = make_terminal_label(s_controls[i], "", 0, 0);
        lv_obj_set_style_text_align(s_control_labels[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_center(s_control_labels[i]);
    }
}

static void style_controls(const companion_theme_t *theme, passport_key_t key)
{
    for (unsigned i = 0; i < 3; ++i) {
        bool down = key == TOUCH_A + i;
        lv_obj_set_style_border_color(s_controls[i], lv_color_hex(theme->border), 0);
        lv_obj_set_style_bg_color(s_controls[i], lv_color_hex(down ? theme->accent : theme->track), 0);
        lv_obj_set_style_text_color(s_control_labels[i], lv_color_hex(down ? theme->background : theme->primary), 0);
    }
}

static void style_touch_screen(const companion_theme_t *theme)
{
    lv_obj_set_style_text_color(s_battery_label, lv_color_hex(theme->primary), 0);
    if (s_ring) {
        lv_obj_set_style_arc_color(s_ring, lv_color_hex(theme->track), LV_PART_MAIN);
        lv_obj_set_style_arc_color(s_ring, lv_color_hex(theme->accent), LV_PART_INDICATOR);
    }
    lv_obj_t *panels[] = {s_header_box, s_goal_card, s_insight_card, s_settings_card};
    for (int i = 0; i < 4; ++i) {
        if (!s_round && (i == 1 || i == 2)) continue;
        lv_obj_set_style_border_width(panels[i], 0, 0);
        lv_obj_set_style_shadow_width(panels[i], 0, 0);
        lv_obj_set_style_bg_opa(panels[i], LV_OPA_TRANSP, 0);
    }
    style_controls(theme, TOUCH_NONE);
}
#endif

static void apply_language(passport_language_t language)
{
    const companion_copy_t *copy = copy_for_language(language);
    s_ui_language = language;
#ifdef PASSPORT_M5STACK
    update_controls();
#endif
    lv_label_set_text(s_brand_label, copy->app_name);
#ifdef PASSPORT_M5STACK
    lv_label_set_text(s_status_label, "AI Passport");
#else
    lv_label_set_text(s_status_label, copy->terminal_name);
#endif
    lv_label_set_text(s_nav_label, copy->navigation);
    lv_label_set_text(s_footer_label, copy->footer);
    lv_label_set_text_fmt(s_chat_hq_name_label, "%s >", copy->hq_name);
    lv_label_set_text(s_settings_title_label, copy->settings_title);
    lv_label_set_text(s_settings_connection_title_label, copy->connection_title);
    lv_label_set_text(s_settings_firmware_title_label, copy->firmware_title);
    lv_label_set_text(s_settings_theme_title_label, copy->theme_title);
    lv_label_set_text(s_settings_volume_title_label, copy->volume_title);
    lv_label_set_text(s_settings_controls_label, copy->settings_controls);
    render_settings();
    s_rendered_revision = UINT32_MAX;
}

static void apply_theme(void)
{
    const companion_theme_t *theme = current_theme();
    lv_obj_set_style_bg_color(s_screen, lv_color_hex(theme->background), 0);
    lv_obj_set_style_text_color(s_brand_label, lv_color_hex(theme->primary), 0);
    lv_obj_set_style_text_color(s_status_label, lv_color_hex(theme->primary), 0);
    lv_obj_set_style_text_color(s_goal_caption, lv_color_hex(theme->secondary), 0);
    lv_obj_set_style_text_color(s_progress_label, lv_color_hex(theme->primary), 0);
    lv_obj_set_style_text_color(s_goal_label, lv_color_hex(theme->primary), 0);
    lv_obj_set_style_text_color(s_nav_label, lv_color_hex(theme->secondary), 0);
    lv_obj_set_style_text_color(s_insight_caption, lv_color_hex(theme->secondary), 0);
    lv_obj_set_style_text_color(s_insight_label, lv_color_hex(theme->primary), 0);
    lv_obj_set_style_text_color(s_footer_label, lv_color_hex(theme->secondary), 0);
    lv_obj_set_style_text_color(s_voice_title, lv_color_hex(theme->accent), 0);
    lv_obj_set_style_text_color(s_voice_hint, lv_color_hex(theme->secondary), 0);
    lv_obj_set_style_text_color(s_chat_card, lv_color_hex(theme->primary), 0);
    lv_obj_set_style_text_color(s_settings_card, lv_color_hex(theme->primary), 0);
    lv_obj_set_style_text_color(s_chat_user_name_label, lv_color_hex(theme->accent), 0);
    lv_obj_set_style_text_color(s_chat_user_label, lv_color_hex(theme->primary), 0);
    lv_obj_set_style_text_color(s_chat_answer_label, lv_color_hex(theme->primary), 0);
    lv_obj_set_style_text_color(s_chat_status_label, lv_color_hex(theme->accent), 0);
    lv_obj_set_style_text_color(s_settings_theme_label, lv_color_hex(theme->primary), 0);
    lv_obj_set_style_text_color(s_settings_ble_label, lv_color_hex(theme->accent), 0);
    lv_obj_set_style_text_color(s_settings_volume_label, lv_color_hex(theme->accent), 0);
    lv_obj_set_style_bg_color(s_settings_volume_bar, lv_color_hex(theme->track), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_settings_volume_bar, lv_color_hex(theme->accent), LV_PART_INDICATOR);
    for (unsigned i = 0; i < VOICE_BAR_COUNT; i++) {
        lv_obj_set_style_bg_color(s_voice_bars[i], lv_color_hex(theme->accent), 0);
    }

    lv_obj_t *boxes[] = {
        s_header_box,
        s_goal_card,
        s_insight_card,
        s_settings_card,
        s_voice_panel,
    };
    for (size_t i = 0; i < sizeof(boxes) / sizeof(boxes[0]); i++) {
        lv_obj_set_style_bg_color(boxes[i], lv_color_hex(theme->surface), 0);
        lv_obj_set_style_border_color(boxes[i], lv_color_hex(theme->border), 0);
        lv_obj_set_style_shadow_color(boxes[i], lv_color_hex(theme->accent), 0);
        lv_obj_set_style_shadow_width(boxes[i], theme->glow_opacity ? 5 : 0, 0);
        lv_obj_set_style_shadow_opa(boxes[i], theme->glow_opacity, 0);
    }
#ifdef PASSPORT_M5STACK
    style_touch_screen(theme);
#endif
    lv_obj_set_style_bg_color(s_progress_bar, lv_color_hex(theme->track), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_progress_bar, lv_color_hex(theme->accent), LV_PART_INDICATOR);
    s_rendered_connection_signal = -1;
    render_connection_signal();
    s_rendered_revision = UINT32_MAX;
    if (s_companion_page == COMPANION_PAGE_SETTINGS) render_settings();
    ESP_LOGI(TAG, "界面主题:%s", theme->name);
}

void demo_ble_enter(void)
{
    s_page_active = true;
    s_host_warning = (passport_host_warning_t){ .last_ready_ms = pdTICKS_TO_MS(xTaskGetTickCount()) };
#ifdef CONFIG_PM_ENABLE
    if (!s_interactive_lock) {
        // Keep APB at 80 MHz for I2S, display PWM and SPI. Only the CPU
        // scales. Do not put the board or its USB peripheral into light sleep.
        esp_pm_config_t pm = {
            .max_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,
            .min_freq_mhz = 80,
            .light_sleep_enable = false,
        };
        if (esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "passport", &s_interactive_lock) == ESP_OK) {
            if (esp_pm_configure(&pm) != ESP_OK) ESP_LOGW(TAG, "CPU 调频不可用");
        }
    }
#endif
    s_backlight = 0;
    update_backlight(xTaskGetTickCount(), true);
    s_ptt_active = false;
    s_conversation_open_pending = false;
    s_speaker_active = false;
    s_speaker_abort = false;
    s_speaker_prefill_pending = false;
    s_speaker_end_received = false;
    s_audio_level = 0;
    s_scope_index = 0;
    s_companion_page = COMPANION_PAGE_DASHBOARD;
    s_settings_return_page = COMPANION_PAGE_DASHBOARD;
    s_up_long_active = false;
    s_down_long_active = false;
    s_ptt_route = PTT_ROUTE_NONE;
    s_voice_anim_frame = 0;
    s_voice_feedback_until = 0;
    s_voice_feedback_sent = false;
    s_rendered_connection_signal = -1;
    s_rendered_revision = UINT32_MAX;
    if (!s_codec_lock) s_codec_lock = xSemaphoreCreateMutex();
    if (s_codec_lock && !s_audio_task) {
        xTaskCreate(audio_task, "passport_audio", PASSPORT_AUDIO_STACK, NULL, 5, &s_audio_task);
    }
    if (!s_speaker_queue) {
        s_speaker_queue = xQueueCreate(SPEAKER_QUEUE_DEPTH, sizeof(speaker_queue_item_t));
    } else {
        xQueueReset(s_speaker_queue);
    }
    if (s_speaker_queue && s_audio_task && !s_speaker_task) {
        xTaskCreate(speaker_task, "passport_speaker", PASSPORT_AUDIO_STACK, NULL, 5, &s_speaker_task);
    }

    s_screen = lv_obj_create(NULL);
    lv_obj_remove_flag(s_screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_border_width(s_screen, 0, 0);
    lv_obj_set_style_pad_all(s_screen, 0, 0);

    s_header_box = make_terminal_box(s_screen, 8, 8, 224, 40);
    s_brand_label = make_terminal_label(s_header_box, "伟大的我", 5, 1);
    s_status_label = make_terminal_label(s_header_box, "特工终端", 5, 20);
    for (unsigned i = 0; i < CONNECTION_SIGNAL_BAR_COUNT; i++) {
        const int height = 4 + (int)i * 3;
        s_connection_signal_bars[i] = lv_obj_create(s_header_box);
        lv_obj_remove_flag(s_connection_signal_bars[i], LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(s_connection_signal_bars[i], 4, height);
        lv_obj_set_pos(s_connection_signal_bars[i], 192 + (int)i * 7, 17 - height);
        lv_obj_set_style_border_width(s_connection_signal_bars[i], 0, 0);
        lv_obj_set_style_radius(s_connection_signal_bars[i], 0, 0);
        lv_obj_set_style_pad_all(s_connection_signal_bars[i], 0, 0);
    }

    s_goal_card = make_terminal_box(s_screen, 8, 51, 224, 104);
    s_goal_caption = make_terminal_label(s_goal_card, "↑ 本周目标", 7, 3);
    s_goal_label = make_value_label(s_goal_card, 7, 23, 210, 39);
    lv_label_set_text(s_goal_label, "等待本周目标");
    s_progress_bar = lv_bar_create(s_goal_card);
    lv_obj_set_size(s_progress_bar, 166, 7);
    lv_obj_set_pos(s_progress_bar, 7, 70);
    lv_obj_set_style_radius(s_progress_bar, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(s_progress_bar, 0, LV_PART_INDICATOR);
    lv_bar_set_range(s_progress_bar, 0, 100);
    s_progress_label = make_value_label(s_goal_card, 179, 62, 38, 20);
    lv_obj_set_style_text_align(s_progress_label, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_text(s_progress_label, "0%");
    s_nav_label = make_terminal_label(s_goal_card, "↑ 切换目标  ↓ 翻页", 7, 82);

    s_insight_card = make_terminal_box(s_screen, 8, 158, 224, 154);
    s_insight_caption = make_terminal_label(s_insight_card, "↓ 今日洞察", 7, 3);
    s_insight_label = make_value_label(s_insight_card, 7, 27, 210, 100);
    s_footer_label = make_terminal_label(s_insight_card, "长按 ↑总部对话 ↓记录日志", 7, 132);

    s_chat_card = lv_obj_create(s_screen);
    lv_obj_remove_flag(s_chat_card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(s_chat_card, 8, 51);
    lv_obj_set_size(s_chat_card, 224, 261);
    lv_obj_set_style_bg_opa(s_chat_card, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_chat_card, 0, 0);
    lv_obj_set_style_pad_all(s_chat_card, 0, 0);
    s_chat_user_name_label = make_terminal_label(s_chat_card, "你 >", 48, 3);
    lv_obj_set_size(s_chat_user_name_label, 176, 20);
    lv_label_set_long_mode(s_chat_user_name_label, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_align(s_chat_user_name_label, LV_TEXT_ALIGN_RIGHT, 0);
    s_chat_user_label = make_value_label(s_chat_card, 48, 24, 176, 54);
    lv_obj_set_style_text_align(s_chat_user_label, LV_TEXT_ALIGN_RIGHT, 0);
    s_chat_hq_name_label = make_terminal_label(s_chat_card, "总部 >", 0, 91);
    s_chat_answer_view = lv_obj_create(s_chat_card);
    lv_obj_set_pos(s_chat_answer_view, 0, 112);
    lv_obj_set_size(s_chat_answer_view, 176, CHAT_ANSWER_HEIGHT);
    lv_obj_set_scroll_dir(s_chat_answer_view, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_chat_answer_view, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_bg_opa(s_chat_answer_view, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_chat_answer_view, 0, 0);
    lv_obj_set_style_pad_all(s_chat_answer_view, 0, 0);
    s_chat_answer_label = make_value_label(s_chat_answer_view, 0, 0, 176, LV_SIZE_CONTENT);
    s_chat_status_label = make_terminal_label(s_chat_card, "长按上键说话_ ", 0, 239);
    lv_obj_add_flag(s_chat_card, LV_OBJ_FLAG_HIDDEN);

    s_settings_card = make_terminal_box(s_screen, 0, 0, 240, 320);
    s_settings_title_label = make_terminal_label(s_settings_card, "系统设置", 10, 8);
    s_settings_connection_title_label = make_terminal_label(s_settings_card, "连接状态", 10, 40);
    s_settings_ble_label = make_terminal_label(s_settings_card, "[等待 App 连接]", 10, 64);
    s_settings_firmware_title_label = make_terminal_label(s_settings_card, "固件版本", 10, 96);
    lv_obj_t *version = make_terminal_label(s_settings_card, "AI Passport " PASSPORT_UI_VERSION, 10, 120);
    (void)version; // Repositioned on touch displays.
    s_settings_theme_title_label = make_terminal_label(s_settings_card, "主题选择", 10, 152);
    s_settings_theme_label = make_terminal_label(s_settings_card, "[琥珀]  1/4", 10, 176);
    s_settings_volume_title_label = make_terminal_label(s_settings_card, "音量", 10, 208);
    s_settings_volume_label = make_value_label(s_settings_card, 168, 208, 60, 24);
    lv_obj_set_style_text_align(s_settings_volume_label, LV_TEXT_ALIGN_RIGHT, 0);
    s_settings_volume_bar = lv_bar_create(s_settings_card);
    lv_obj_set_pos(s_settings_volume_bar, 10, 240);
    lv_obj_set_size(s_settings_volume_bar, 218, 8);
    lv_bar_set_range(s_settings_volume_bar, 0, 100);
    lv_obj_set_style_radius(s_settings_volume_bar, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(s_settings_volume_bar, 0, LV_PART_INDICATOR);
    s_settings_controls_label = make_terminal_label(s_settings_card, "", 10, 272);
    lv_obj_add_flag(s_settings_card, LV_OBJ_FLAG_HIDDEN);

    s_voice_panel = make_terminal_box(s_screen, 12, 176, 216, 128);
    s_voice_title = make_value_label(s_voice_panel, 10, 8, 194, 26);
    lv_label_set_text(s_voice_title, "● 正在录音");
    for (unsigned i = 0; i < VOICE_BAR_COUNT; i++) {
        s_voice_bars[i] = lv_obj_create(s_voice_panel);
        lv_obj_remove_flag(s_voice_bars[i], LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(s_voice_bars[i], 12, 5);
        lv_obj_set_pos(s_voice_bars[i], 13 + (int)i * 27, 73);
        lv_obj_set_style_border_width(s_voice_bars[i], 0, 0);
        lv_obj_set_style_radius(s_voice_bars[i], 0, 0);
        lv_obj_set_style_pad_all(s_voice_bars[i], 0, 0);
    }
    s_voice_hint = make_terminal_label(s_voice_panel, "松开按键发送", 10, 100);
    lv_obj_add_flag(s_voice_panel, LV_OBJ_FLAG_HIDDEN);

#ifdef PASSPORT_M5STACK
    layout_touch_screen(version);
#endif
    apply_language(PASSPORT_LANGUAGE_ZH_HANS);
    load_ui_preferences();
    apply_theme();
    show_companion_page(COMPANION_PAGE_DASHBOARD);
    wake_audio_task();
    s_timer = lv_timer_create(tick, 100, NULL);
    lv_screen_load(s_screen);
    if (ble_start() != ESP_OK) {
        s_page_state = BLE_PAGE_FAILED;
    }
}

void demo_ble_exit(void)
{
    s_page_active = false;
#ifdef CONFIG_PM_ENABLE
    if (s_interactive_lock && s_backlight == 100) esp_pm_lock_release(s_interactive_lock);
#endif
    bsp_display_backlight(100);
    s_ptt_active = false;
    s_ptt_route = PTT_ROUTE_NONE;
    s_up_long_active = false;
    s_down_long_active = false;
    s_conversation_open_pending = false;
    abort_speaker_playback();
    for (int i = 0; i < 15 && s_recording; i++) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    if (s_timer) {
        lv_timer_delete(s_timer);
        s_timer = NULL;
    }
    if (s_ui_save_timer && esp_timer_is_active(s_ui_save_timer)) {
        esp_timer_stop(s_ui_save_timer);
        save_ui_preferences();
    }
    ble_stop();
    if (s_screen) {
#ifdef PASSPORT_M5STACK
        s_ring = NULL;
        s_battery_label = NULL;
        memset(s_controls, 0, sizeof(s_controls));
        memset(s_control_labels, 0, sizeof(s_control_labels));
#endif
        lv_obj_delete(s_screen);
        s_screen = NULL;
        s_header_box = NULL;
        s_brand_label = NULL;
        s_status_label = NULL;
        for (unsigned i = 0; i < CONNECTION_SIGNAL_BAR_COUNT; i++) {
            s_connection_signal_bars[i] = NULL;
        }
        s_goal_card = NULL;
        s_goal_caption = NULL;
        s_goal_label = NULL;
        s_progress_bar = NULL;
        s_progress_label = NULL;
        s_nav_label = NULL;
        s_insight_card = NULL;
        s_insight_caption = NULL;
        s_insight_label = NULL;
        s_footer_label = NULL;
        s_voice_panel = NULL;
        s_voice_title = NULL;
        s_voice_hint = NULL;
        for (unsigned i = 0; i < VOICE_BAR_COUNT; i++) {
            s_voice_bars[i] = NULL;
        }
        s_chat_card = NULL;
        s_chat_user_name_label = NULL;
        s_chat_user_label = NULL;
        s_chat_hq_name_label = NULL;
        s_chat_answer_view = NULL;
        s_chat_answer_label = NULL;
        s_chat_status_label = NULL;
        s_settings_card = NULL;
        s_settings_title_label = NULL;
        s_settings_connection_title_label = NULL;
        s_settings_theme_label = NULL;
        s_settings_ble_label = NULL;
        s_settings_firmware_title_label = NULL;
        s_settings_theme_title_label = NULL;
        s_settings_controls_label = NULL;
        s_settings_volume_title_label = NULL;
        s_settings_volume_label = NULL;
        s_settings_volume_bar = NULL;
    }
}

void demo_ble_key(bsp_btn_t button, bsp_btn_ev_t event)
{
    uint32_t now = (uint32_t)xTaskGetTickCount();
    update_backlight(now, true);

    if (s_companion_page == COMPANION_PAGE_SETTINGS) {
        if ((button == BSP_BTN_UP || button == BSP_BTN_DOWN) && event == BSP_BTN_CLICK) {
            unsigned previous = atomic_load(&s_speaker_volume);
            unsigned volume = passport_volume_adjust(previous, button == BSP_BTN_UP ? 1 : -1);
            if (volume != previous) {
                atomic_store(&s_speaker_volume, volume);
                render_settings();
                schedule_ui_save();
            }
        } else if (button == BSP_BTN_OK && event == BSP_BTN_DOUBLE) {
            show_companion_page(s_settings_return_page);
        } else if (button == BSP_BTN_OK && event == BSP_BTN_CLICK) {
            s_theme_index = (s_theme_index + 1) % theme_count();
            apply_theme();
            schedule_ui_save();
        }
        return;
    }

    if (button == BSP_BTN_UP && event == BSP_BTN_CLICK && s_speaker_active) {
        abort_speaker_playback();
        ESP_LOGI(TAG, "上键短按,停止总部语音播放");
        return;
    }

    if (button == BSP_BTN_UP && event == BSP_BTN_LONG
        && s_companion_page != COMPANION_PAGE_SETTINGS) {
        s_up_long_active = true;
        abort_speaker_playback();
        show_companion_page(COMPANION_PAGE_CONVERSATION);
        s_ptt_route = PTT_ROUTE_CONVERSATION;
        s_audio_level = 0;
        s_voice_feedback_until = 0;
        s_voice_feedback_sent = false;
        s_conversation_open_pending = true;
        s_ptt_active = true;
        wake_audio_task();
        ESP_LOGI(TAG, "上键长按,进入总部对话并请求录音");
        return;
    }

    if (button == BSP_BTN_UP && event == BSP_BTN_RELEASE && s_up_long_active) {
        s_voice_feedback_sent = s_recording;
        s_ptt_active = false;
        s_up_long_active = false;
        s_conversation_open_pending = false;
        s_voice_feedback_until = now + pdMS_TO_TICKS(VOICE_FEEDBACK_MS);
        if (!s_voice_feedback_sent) {
            request_feedback(passport_host_warn(&s_host_warning, pdTICKS_TO_MS(now), s_voice_ready, true)
                             ? CUE_NO_HOST : CUE_FAILED);
        }
        ESP_LOGI(TAG, "上键松开,录音%s", s_voice_feedback_sent ? "已发送" : "未发送");
        return;
    }

    if (button == BSP_BTN_DOWN && event == BSP_BTN_LONG
        && s_companion_page != COMPANION_PAGE_SETTINGS) {
        s_visible_log_result = 0;
        atomic_store(&s_log_result, 0);
        s_down_long_active = true;
        abort_speaker_playback();
        show_companion_page(COMPANION_PAGE_DASHBOARD);
        s_ptt_route = PTT_ROUTE_LOG;
        s_audio_level = 0;
        s_voice_feedback_until = 0;
        s_voice_feedback_sent = false;
        s_conversation_open_pending = false;
        s_ptt_active = true;
        wake_audio_task();
        ESP_LOGI(TAG, "下键长按,记录日志");
        return;
    }

    if (button == BSP_BTN_DOWN && event == BSP_BTN_RELEASE && s_down_long_active) {
        s_voice_feedback_sent = s_recording;
        s_ptt_active = false;
        s_down_long_active = false;
        s_voice_feedback_until = now + pdMS_TO_TICKS(VOICE_FEEDBACK_MS);
        if (!s_voice_feedback_sent) {
            s_visible_log_result = s_voice_ready ? -1 : 0;
            request_feedback(passport_host_warn(&s_host_warning, pdTICKS_TO_MS(now), s_voice_ready, true)
                             ? CUE_NO_HOST : CUE_FAILED);
        }
        ESP_LOGI(TAG, "下键松开,日志录音%s", s_voice_feedback_sent ? "已发送" : "未发送");
        return;
    }

    if (button == BSP_BTN_UP && event == BSP_BTN_CLICK) {
        if (s_companion_page == COMPANION_PAGE_CONVERSATION) {
            show_companion_page(COMPANION_PAGE_DASHBOARD);
            ESP_LOGI(TAG, "上键短按,返回主页");
            return;
        }
        s_scope_index = passport_next_goal(s_scope_index);
        s_rendered_revision = UINT32_MAX;
        ESP_LOGI(TAG, "目标切换:%u", s_scope_index);
        return;
    }

    if (button == BSP_BTN_DOWN && event == BSP_BTN_CLICK) {
        if (s_companion_page == COMPANION_PAGE_CONVERSATION) {
            show_companion_page(COMPANION_PAGE_DASHBOARD);
            return;
        }
        portENTER_CRITICAL(&s_board_lock);
        passport_insight_next(&s_insight);
        unsigned page = s_insight.index + 1;
        unsigned count = s_insight.count;
        portEXIT_CRITICAL(&s_board_lock);
        if (count > 1) s_rendered_revision = UINT32_MAX;
        ESP_LOGI(TAG, "洞察翻页:%u/%u", count ? page : 0, count);
        return;
    }

    if (button == BSP_BTN_OK && event == BSP_BTN_DOUBLE) {
        if (s_companion_page != COMPANION_PAGE_SETTINGS) {
            s_settings_return_page = s_companion_page;
            show_companion_page(COMPANION_PAGE_SETTINGS);
            ESP_LOGI(TAG, "双击确定键,进入全屏设置");
        }
        return;
    }

    if (button == BSP_BTN_OK && event == BSP_BTN_CLICK) {
        s_theme_index = (s_theme_index + 1) % theme_count();
        apply_theme();
        schedule_ui_save();
    }
}

#ifdef PASSPORT_M5STACK
void demo_ble_touch(bool a, bool b, int x, int y)
{
    static passport_press_t press;
    bool settings = s_companion_page == COMPANION_PAGE_SETTINGS;
    passport_key_t key = a ? TOUCH_A : b ? TOUCH_B : x < 0 ? TOUCH_NONE :
                         passport_touch_key(s_round, settings, x, y);
    passport_key_t active = press.key;
    passport_action_t action = passport_press_update(&press, key, lv_tick_get());
    if (active != press.key) style_controls(current_theme(), press.key);
    if (action == KEY_PRESS) {
        update_backlight(xTaskGetTickCount(), true);
    } else if (action != KEY_IDLE) {
        bsp_btn_t button = active == TOUCH_A ? BSP_BTN_UP : active == TOUCH_B ? BSP_BTN_DOWN : BSP_BTN_OK;
        bsp_btn_ev_t event = action == KEY_HOLD ? BSP_BTN_LONG : action == KEY_RELEASE ? BSP_BTN_RELEASE :
                             active == TOUCH_SETTINGS ? BSP_BTN_DOUBLE : BSP_BTN_CLICK;
        demo_ble_key(button, event);
    }
}
#endif
