#include "hid_gamepad.h"
#include <stddef.h>

#define HID_ITEM_TYPE_MAIN   0
#define HID_ITEM_TYPE_GLOBAL 1
#define HID_ITEM_TYPE_LOCAL  2

#define HID_MAIN_INPUT      8
#define HID_MAIN_COLLECTION 10
#define HID_MAIN_END_COLL   12

#define HID_GLOBAL_USAGE_PAGE  0
#define HID_GLOBAL_LOGICAL_MIN 1
#define HID_GLOBAL_LOGICAL_MAX 2
#define HID_GLOBAL_REPORT_SIZE 7
#define HID_GLOBAL_REPORT_ID   8
#define HID_GLOBAL_REPORT_CNT  9
#define HID_GLOBAL_PUSH        10
#define HID_GLOBAL_POP         11

#define HID_LOCAL_USAGE     0
#define HID_LOCAL_USAGE_MIN 1
#define HID_LOCAL_USAGE_MAX 2

#define HID_USAGE_PAGE_DESKTOP    0x01
#define HID_USAGE_PAGE_SIMULATION 0x02
#define HID_USAGE_PAGE_BUTTON     0x09
#define HID_USAGE_PAGE_CONSUMER   0x0C

#define HID_USAGE_JOYSTICK   0x04
#define HID_USAGE_GAMEPAD    0x05
#define HID_USAGE_X          0x30
#define HID_USAGE_Y          0x31
#define HID_USAGE_Z          0x32
#define HID_USAGE_RX         0x33
#define HID_USAGE_RY         0x34
#define HID_USAGE_RZ         0x35
#define HID_USAGE_SLIDER     0x36
#define HID_USAGE_DIAL       0x37
#define HID_USAGE_HAT        0x39
#define HID_USAGE_DPAD_UP    0x90
#define HID_USAGE_DPAD_DOWN  0x91
#define HID_USAGE_DPAD_RIGHT 0x92
#define HID_USAGE_DPAD_LEFT  0x93

#define HID_USAGE_SIM_ACCEL 0xC4
#define HID_USAGE_SIM_BRAKE 0xC5

#define HID_USAGE_AC_HOME 0x0223
#define HID_USAGE_AC_BACK 0x0224

#define HID_MAX_LOCAL_USAGES 32
#define HID_GLOBAL_STACK_MAX 4
#define HID_MAX_CANDIDATE_IDS 4

typedef struct
{
    uint16_t usage_page;
    int32_t logical_min;
    int32_t logical_max;
    uint16_t report_size;
    uint16_t report_count;
    uint8_t report_id;
    uint8_t has_report_id;
} hid_global_state_t;

typedef struct
{
    uint8_t id;
    uint8_t has_id;
    uint16_t score;
} hid_report_score_t;

static void hid_zero_bytes(void *dst, int size)
{
    uint8_t *p = (uint8_t *)dst;
    int i;
    for (i = 0; i < size; i++)
        p[i] = 0;
}

static void hid_copy_bytes(void *dst, const void *src, int size)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    int i;
    for (i = 0; i < size; i++)
        d[i] = s[i];
}

static uint8_t hid_select_btn_profile(uint16_t vid, uint16_t pid)
{
    /* Classic PS2-to-USB / Twin USB / DragonRise adapters use Triangle=1, Circle=2, Cross=3, Square=4 */
    if (vid == 0x0810 || vid == 0x0079 || (vid == 0x0E8F && (pid == 0x0003 || pid == 0x0012 || pid == 0x3013)))
        return HID_BTN_PROFILE_PS2_ADAPTER;

    /* Nintendo Switch Pro / Horipad DirectInput layout */
    if (vid == 0x057E || vid == 0x0F0D)
        return HID_BTN_PROFILE_NINTENDO_DINPUT;

    /* Xbox-face DirectInput PC controllers (GameSir / PowerA / 8BitDo USB non-sparse) */
    if (vid == 0x3537 || vid == 0x20D6 || vid == 0x2DC8)
        return HID_BTN_PROFILE_XBOX_DINPUT;

    return HID_BTN_PROFILE_PC_DINPUT;
}

static uint32_t hid_read_u32_le(const uint8_t *p, int size)
{
    uint32_t v = 0;
    int i;
    for (i = 0; i < size && i < 4; i++)
        v |= ((uint32_t)p[i]) << (i * 8);
    return v;
}

static int32_t hid_read_s32_le(const uint8_t *p, int size)
{
    uint32_t v = hid_read_u32_le(p, size);
    if (size == 1 && (v & 0x80U))
        v |= 0xFFFFFF00U;
    else if (size == 2 && (v & 0x8000U))
        v |= 0xFFFF0000U;
    return (int32_t)v;
}

static int32_t hid_extract_bits(const uint8_t *buf, int buf_len, uint16_t bit_offset, uint8_t bit_size, int is_signed)
{
    uint32_t val = 0;
    uint8_t i;

    if (bit_size == 0 || bit_size > 32)
        return 0;

    for (i = 0; i < bit_size; i++) {
        uint16_t bit = (uint16_t)(bit_offset + i);
        int byte_idx = (int)(bit >> 3);
        if (byte_idx >= buf_len)
            break;
        if (buf[byte_idx] & (1U << (bit & 7)))
            val |= (1U << i);
    }

    if (is_signed && bit_size < 32 && (val & (1U << (bit_size - 1))))
        val |= (~0U) << bit_size;

    return (int32_t)val;
}

static int32_t hid_normalize_u8(const hid_field_t *f, const uint8_t *buf, int len, uint8_t default_val)
{
    int is_signed;
    int32_t raw;
    uint32_t span, num, den;
    int32_t scaled;

    if (!f->present || f->bit_size == 0)
        return default_val;

    is_signed = (f->logical_min < 0);
    raw = hid_extract_bits(buf, len, f->bit_offset, f->bit_size, is_signed);

    if (raw < f->logical_min)
        raw = f->logical_min;
    if (raw > f->logical_max)
        raw = f->logical_max;

    if (f->logical_max <= f->logical_min)
        return default_val;

    span = (uint32_t)f->logical_max - (uint32_t)f->logical_min;
    num = (uint32_t)raw - (uint32_t)f->logical_min;

    if (span == 255U) {
        scaled = (int32_t)num;
    } else if (span == 65535U) {
        scaled = (int32_t)(num >> 8);
    } else {
        den = span;
        while (den > 65535U) {
            num >>= 1;
            den >>= 1;
        }
        scaled = (den > 0U) ? (int32_t)((num * 255U) / den) : default_val;
    }

    if (scaled < 0)
        scaled = 0;
    if (scaled > 255)
        scaled = 255;

    return scaled;
}

static uint8_t hid_scale_axis(const hid_field_t *f, const uint8_t *buf, int len)
{
    int32_t scaled = hid_normalize_u8(f, buf, len, 0x7F);

    if (!f->present || f->bit_size == 0)
        return 0x7F;

    if (scaled > 116 && scaled < 140)
        scaled = 128;

    return (uint8_t)scaled;
}

static uint8_t hid_scale_trigger(const hid_field_t *f, const uint8_t *buf, int len)
{
    if (!f->present || f->bit_size == 0)
        return 0;

    return (uint8_t)hid_normalize_u8(f, buf, len, 0);
}

void hid_gamepad_init_fallback(hid_gamepad_layout_t *out, uint16_t vid, uint16_t pid)
{
    int i;

    hid_zero_bytes(out, sizeof(*out));
    out->valid = 1;
    out->is_gamepad = 1;
    out->has_report_id = 0;
    out->report_id = 0;
    out->btn_profile = hid_select_btn_profile(vid, pid);

    /* Classic 8-byte generic USB / DragonRise / PS2-to-USB layout:
       b0=LX, b1=LY, b3=RX, b4=RY, b5[3:0]=Hat, b5[7:4]=Btn1..4, b6[7:0]=Btn5..12 */
    out->axes[HID_AXIS_LX].present = 1;
    out->axes[HID_AXIS_LX].bit_offset = 0;
    out->axes[HID_AXIS_LX].bit_size = 8;
    out->axes[HID_AXIS_LX].logical_min = 0;
    out->axes[HID_AXIS_LX].logical_max = 255;

    out->axes[HID_AXIS_LY].present = 1;
    out->axes[HID_AXIS_LY].bit_offset = 8;
    out->axes[HID_AXIS_LY].bit_size = 8;
    out->axes[HID_AXIS_LY].logical_min = 0;
    out->axes[HID_AXIS_LY].logical_max = 255;

    out->axes[HID_AXIS_RX].present = 1;
    out->axes[HID_AXIS_RX].bit_offset = 24;
    out->axes[HID_AXIS_RX].bit_size = 8;
    out->axes[HID_AXIS_RX].logical_min = 0;
    out->axes[HID_AXIS_RX].logical_max = 255;

    out->axes[HID_AXIS_RY].present = 1;
    out->axes[HID_AXIS_RY].bit_offset = 32;
    out->axes[HID_AXIS_RY].bit_size = 8;
    out->axes[HID_AXIS_RY].logical_min = 0;
    out->axes[HID_AXIS_RY].logical_max = 255;

    out->hat.present = 1;
    out->hat.bit_offset = 40;
    out->hat.bit_size = 4;
    out->hat.logical_min = 0;
    out->hat.logical_max = 7;

    out->btn_count = 12;
    out->btn_present_mask = 0x0FFF;
    for (i = 0; i < 12; i++)
        out->btn_bit_offset[i] = (uint16_t)(44 + i);
}

static int hid_find_or_add_score(hid_report_score_t scores[HID_MAX_CANDIDATE_IDS], int *count, uint8_t has_id, uint8_t id)
{
    int i;
    for (i = 0; i < *count; i++) {
        if (scores[i].has_id == has_id && scores[i].id == id)
            return i;
    }
    if (*count >= HID_MAX_CANDIDATE_IDS)
        return -1;
    i = (*count)++;
    scores[i].has_id = has_id;
    scores[i].id = id;
    scores[i].score = 0;
    return i;
}

/*
 * Pass 1: score every Report ID inside Joystick/Gamepad Application Collections so multi-report
 * descriptors pick the richest gamepad input report (and detect Twin USB dual-gamepad IDs)
 * without allocating multiple full layout structs on the IOP stack.
 */
static int hid_scan_best_report_id(const uint8_t *desc, int len,
                                   uint8_t *has_id_out, uint8_t *best_id_out,
                                   uint8_t *has_sec_out, uint8_t *sec_id_out)
{
    hid_global_state_t global;
    hid_global_state_t stack[HID_GLOBAL_STACK_MAX];
    hid_report_score_t scores[HID_MAX_CANDIDATE_IDS];
    int score_cnt = 0;
    int stack_sp = 0;
    uint16_t local_usages[HID_MAX_LOCAL_USAGES];
    int local_usage_cnt = 0;
    uint16_t usage_min = 0, usage_max = 0;
    int has_usage_range = 0;
    int coll_depth = 0;
    int in_gamepad_app = 0;
    int found_gamepad = 0;
    int pos = 0;
    int best_idx = -1;
    int i;

    hid_zero_bytes(&global, sizeof(global));
    hid_zero_bytes(scores, sizeof(scores));

    while (pos < len) {
        uint8_t prefix = desc[pos++];
        int size_code, data_size, item_type, item_tag;
        const uint8_t *data;

        if (prefix == 0xFE) {
            if (pos + 2 > len)
                break;
            data_size = desc[pos];
            pos += 2 + data_size;
            continue;
        }

        size_code = prefix & 0x03;
        data_size = (size_code == 3) ? 4 : size_code;
        item_type = (prefix >> 2) & 0x03;
        item_tag = (prefix >> 4) & 0x0F;

        if (pos + data_size > len)
            break;
        data = desc + pos;
        pos += data_size;

        if (item_type == HID_ITEM_TYPE_GLOBAL) {
            switch (item_tag) {
                case HID_GLOBAL_USAGE_PAGE:
                    global.usage_page = (uint16_t)hid_read_u32_le(data, data_size);
                    break;
                case HID_GLOBAL_REPORT_SIZE:
                    global.report_size = (uint16_t)hid_read_u32_le(data, data_size);
                    break;
                case HID_GLOBAL_REPORT_CNT:
                    global.report_count = (uint16_t)hid_read_u32_le(data, data_size);
                    break;
                case HID_GLOBAL_REPORT_ID:
                    global.report_id = (uint8_t)hid_read_u32_le(data, data_size);
                    global.has_report_id = 1;
                    break;
                case HID_GLOBAL_PUSH:
                    if (stack_sp < HID_GLOBAL_STACK_MAX)
                        hid_copy_bytes(&stack[stack_sp++], &global, sizeof(global));
                    break;
                case HID_GLOBAL_POP:
                    if (stack_sp > 0)
                        hid_copy_bytes(&global, &stack[--stack_sp], sizeof(global));
                    break;
                default:
                    break;
            }
        } else if (item_type == HID_ITEM_TYPE_LOCAL) {
            switch (item_tag) {
                case HID_LOCAL_USAGE:
                    if (local_usage_cnt < HID_MAX_LOCAL_USAGES)
                        local_usages[local_usage_cnt++] = (uint16_t)(hid_read_u32_le(data, data_size) & 0xFFFFU);
                    break;
                case HID_LOCAL_USAGE_MIN:
                    usage_min = (uint16_t)(hid_read_u32_le(data, data_size) & 0xFFFFU);
                    has_usage_range = 1;
                    break;
                case HID_LOCAL_USAGE_MAX:
                    usage_max = (uint16_t)(hid_read_u32_le(data, data_size) & 0xFFFFU);
                    has_usage_range = 1;
                    break;
                default:
                    break;
            }
        } else if (item_type == HID_ITEM_TYPE_MAIN) {
            if (item_tag == HID_MAIN_COLLECTION) {
                uint32_t coll_type = hid_read_u32_le(data, data_size);
                if (coll_depth == 0 && coll_type == 0x01) {
                    uint16_t app_usage = local_usage_cnt > 0 ? local_usages[0] : 0;
                    if (global.usage_page == HID_USAGE_PAGE_DESKTOP &&
                        (app_usage == HID_USAGE_JOYSTICK || app_usage == HID_USAGE_GAMEPAD)) {
                        in_gamepad_app = 1;
                        found_gamepad = 1;
                    } else {
                        in_gamepad_app = 0;
                    }
                }
                coll_depth++;
            } else if (item_tag == HID_MAIN_END_COLL) {
                if (coll_depth > 0)
                    coll_depth--;
                if (coll_depth == 0)
                    in_gamepad_app = 0;
            } else if (item_tag == HID_MAIN_INPUT && in_gamepad_app) {
                uint32_t flags = hid_read_u32_le(data, data_size);
                int is_const = (flags & 0x01) != 0;
                if (!is_const) {
                    int idx = hid_find_or_add_score(scores, &score_cnt, global.has_report_id, global.report_id);
                    if (idx >= 0) {
                        uint16_t cnt = global.report_count;
                        uint16_t j;
                        for (j = 0; j < cnt; j++) {
                            uint16_t usage = 0;
                            if (has_usage_range) {
                                uint32_t u = (uint32_t)usage_min + j;
                                usage = (u <= usage_max) ? (uint16_t)u : usage_max;
                            } else if (local_usage_cnt > 0) {
                                usage = (j < (uint16_t)local_usage_cnt) ? local_usages[j] : local_usages[local_usage_cnt - 1];
                            }
                            if (global.usage_page == HID_USAGE_PAGE_DESKTOP &&
                                ((usage >= HID_USAGE_X && usage <= HID_USAGE_DIAL) ||
                                 usage == HID_USAGE_HAT ||
                                 (usage >= HID_USAGE_DPAD_UP && usage <= HID_USAGE_DPAD_LEFT))) {
                                scores[idx].score = (uint16_t)(scores[idx].score + 4);
                            } else if (global.usage_page == HID_USAGE_PAGE_SIMULATION &&
                                       (usage == HID_USAGE_SIM_ACCEL || usage == HID_USAGE_SIM_BRAKE)) {
                                scores[idx].score = (uint16_t)(scores[idx].score + 4);
                            } else if (global.usage_page == HID_USAGE_PAGE_BUTTON && global.report_size == 1 &&
                                       usage >= 1 && usage <= HID_MAX_BUTTONS) {
                                scores[idx].score = (uint16_t)(scores[idx].score + 1);
                            }
                        }
                    }
                }
            }

            local_usage_cnt = 0;
            usage_min = 0;
            usage_max = 0;
            has_usage_range = 0;
        }
    }

    if (!found_gamepad || score_cnt == 0)
        return 0;

    best_idx = 0;
    for (i = 1; i < score_cnt; i++) {
        if (scores[i].score > scores[best_idx].score)
            best_idx = i;
    }

    *has_id_out = scores[best_idx].has_id;
    *best_id_out = scores[best_idx].id;
    *has_sec_out = 0;
    *sec_id_out = 0;

    /* Detect Twin USB dual-gamepad report IDs (identical non-trivial gamepad score on second ID) */
    if (scores[best_idx].has_id && scores[best_idx].score >= 8) {
        for (i = 0; i < score_cnt; i++) {
            if (i != best_idx && scores[i].has_id && scores[i].score == scores[best_idx].score) {
                *has_sec_out = 1;
                *sec_id_out = scores[i].id;
                break;
            }
        }
    }

    return 1;
}

int hid_gamepad_parse_descriptor(const uint8_t *desc, int len, uint16_t vid, uint16_t pid, hid_gamepad_layout_t *out)
{
    hid_global_state_t global;
    hid_global_state_t stack[HID_GLOBAL_STACK_MAX];
    int stack_sp = 0;
    uint16_t local_usages[HID_MAX_LOCAL_USAGES];
    int local_usage_cnt = 0;
    uint16_t usage_min = 0, usage_max = 0;
    int has_usage_range = 0;
    int coll_depth = 0;
    int in_gamepad_app = 0;
    int pos = 0;
    uint16_t bit_pos = 0;
    uint8_t target_has_id = 0;
    uint8_t target_id = 0;
    uint8_t sec_has_id = 0;
    uint8_t sec_id = 0;
    hid_field_t raw_z, raw_rx, raw_ry, raw_rz, raw_slider, raw_dial;
    hid_field_t raw_acc, raw_brk;

    hid_zero_bytes(out, sizeof(*out));
    hid_zero_bytes(&global, sizeof(global));
    hid_zero_bytes(&raw_z, sizeof(raw_z));
    hid_zero_bytes(&raw_rx, sizeof(raw_rx));
    hid_zero_bytes(&raw_ry, sizeof(raw_ry));
    hid_zero_bytes(&raw_rz, sizeof(raw_rz));
    hid_zero_bytes(&raw_slider, sizeof(raw_slider));
    hid_zero_bytes(&raw_dial, sizeof(raw_dial));
    hid_zero_bytes(&raw_acc, sizeof(raw_acc));
    hid_zero_bytes(&raw_brk, sizeof(raw_brk));
    out->btn_profile = hid_select_btn_profile(vid, pid);

    if (desc == NULL || len <= 0)
        return 0;

    if (!hid_scan_best_report_id(desc, len, &target_has_id, &target_id, &sec_has_id, &sec_id))
        return 0;

    out->is_gamepad = 1;
    out->has_report_id = target_has_id;
    out->report_id = target_id;
    out->has_secondary_report = sec_has_id;
    out->secondary_report_id = sec_id;
    bit_pos = target_has_id ? 8 : 0;

    while (pos < len) {
        uint8_t prefix = desc[pos++];
        int size_code, data_size, item_type, item_tag;
        const uint8_t *data;

        if (prefix == 0xFE) {
            if (pos + 2 > len)
                break;
            data_size = desc[pos];
            pos += 2 + data_size;
            continue;
        }

        size_code = prefix & 0x03;
        data_size = (size_code == 3) ? 4 : size_code;
        item_type = (prefix >> 2) & 0x03;
        item_tag = (prefix >> 4) & 0x0F;

        if (pos + data_size > len)
            break;
        data = desc + pos;
        pos += data_size;

        if (item_type == HID_ITEM_TYPE_GLOBAL) {
            switch (item_tag) {
                case HID_GLOBAL_USAGE_PAGE:
                    global.usage_page = (uint16_t)hid_read_u32_le(data, data_size);
                    break;
                case HID_GLOBAL_LOGICAL_MIN:
                    global.logical_min = hid_read_s32_le(data, data_size);
                    break;
                case HID_GLOBAL_LOGICAL_MAX:
                    global.logical_max = hid_read_s32_le(data, data_size);
                    break;
                case HID_GLOBAL_REPORT_SIZE:
                    global.report_size = (uint16_t)hid_read_u32_le(data, data_size);
                    break;
                case HID_GLOBAL_REPORT_CNT:
                    global.report_count = (uint16_t)hid_read_u32_le(data, data_size);
                    break;
                case HID_GLOBAL_REPORT_ID:
                    global.report_id = (uint8_t)hid_read_u32_le(data, data_size);
                    global.has_report_id = 1;
                    break;
                case HID_GLOBAL_PUSH:
                    if (stack_sp < HID_GLOBAL_STACK_MAX)
                        hid_copy_bytes(&stack[stack_sp++], &global, sizeof(global));
                    break;
                case HID_GLOBAL_POP:
                    if (stack_sp > 0)
                        hid_copy_bytes(&global, &stack[--stack_sp], sizeof(global));
                    break;
                default:
                    break;
            }
        } else if (item_type == HID_ITEM_TYPE_LOCAL) {
            switch (item_tag) {
                case HID_LOCAL_USAGE:
                    if (local_usage_cnt < HID_MAX_LOCAL_USAGES)
                        local_usages[local_usage_cnt++] = (uint16_t)(hid_read_u32_le(data, data_size) & 0xFFFFU);
                    break;
                case HID_LOCAL_USAGE_MIN:
                    usage_min = (uint16_t)(hid_read_u32_le(data, data_size) & 0xFFFFU);
                    has_usage_range = 1;
                    break;
                case HID_LOCAL_USAGE_MAX:
                    usage_max = (uint16_t)(hid_read_u32_le(data, data_size) & 0xFFFFU);
                    has_usage_range = 1;
                    break;
                default:
                    break;
            }
        } else if (item_type == HID_ITEM_TYPE_MAIN) {
            if (item_tag == HID_MAIN_COLLECTION) {
                uint32_t coll_type = hid_read_u32_le(data, data_size);
                if (coll_depth == 0 && coll_type == 0x01) {
                    uint16_t app_usage = local_usage_cnt > 0 ? local_usages[0] : 0;
                    if (global.usage_page == HID_USAGE_PAGE_DESKTOP &&
                        (app_usage == HID_USAGE_JOYSTICK || app_usage == HID_USAGE_GAMEPAD)) {
                        in_gamepad_app = 1;
                    } else {
                        in_gamepad_app = 0;
                    }
                }
                coll_depth++;
            } else if (item_tag == HID_MAIN_END_COLL) {
                if (coll_depth > 0)
                    coll_depth--;
                if (coll_depth == 0)
                    in_gamepad_app = 0;
            } else if (item_tag == HID_MAIN_INPUT) {
                int matches_target = (!target_has_id && !global.has_report_id) ||
                                     (target_has_id && global.has_report_id && global.report_id == target_id);
                if (matches_target) {
                    uint32_t flags = hid_read_u32_le(data, data_size);
                    int is_const = (flags & 0x01) != 0;
                    uint16_t count = global.report_count;
                    uint16_t size = global.report_size;
                    uint16_t i;

                    if (in_gamepad_app && !is_const) {
                        for (i = 0; i < count; i++) {
                            uint16_t usage = 0;
                            if (has_usage_range) {
                                uint32_t u = (uint32_t)usage_min + i;
                                usage = (u <= usage_max) ? (uint16_t)u : usage_max;
                            } else if (local_usage_cnt > 0) {
                                usage = (i < (uint16_t)local_usage_cnt) ? local_usages[i] : local_usages[local_usage_cnt - 1];
                            }

                            if (global.usage_page == HID_USAGE_PAGE_DESKTOP) {
                                hid_field_t *dst = NULL;
                                if (usage == HID_USAGE_X && !out->axes[HID_AXIS_LX].present)
                                    dst = &out->axes[HID_AXIS_LX];
                                else if (usage == HID_USAGE_Y && !out->axes[HID_AXIS_LY].present)
                                    dst = &out->axes[HID_AXIS_LY];
                                else if (usage == HID_USAGE_Z && !raw_z.present)
                                    dst = &raw_z;
                                else if (usage == HID_USAGE_RX && !raw_rx.present)
                                    dst = &raw_rx;
                                else if (usage == HID_USAGE_RY && !raw_ry.present)
                                    dst = &raw_ry;
                                else if (usage == HID_USAGE_RZ && !raw_rz.present)
                                    dst = &raw_rz;
                                else if (usage == HID_USAGE_SLIDER && !raw_slider.present)
                                    dst = &raw_slider;
                                else if (usage == HID_USAGE_DIAL && !raw_dial.present)
                                    dst = &raw_dial;
                                else if (usage == HID_USAGE_HAT && !out->hat.present)
                                    dst = &out->hat;
                                else if (usage == HID_USAGE_DPAD_UP && !out->dpad[HID_DPAD_UP].present)
                                    dst = &out->dpad[HID_DPAD_UP];
                                else if (usage == HID_USAGE_DPAD_DOWN && !out->dpad[HID_DPAD_DOWN].present)
                                    dst = &out->dpad[HID_DPAD_DOWN];
                                else if (usage == HID_USAGE_DPAD_RIGHT && !out->dpad[HID_DPAD_RIGHT].present)
                                    dst = &out->dpad[HID_DPAD_RIGHT];
                                else if (usage == HID_USAGE_DPAD_LEFT && !out->dpad[HID_DPAD_LEFT].present)
                                    dst = &out->dpad[HID_DPAD_LEFT];

                                if (dst != NULL) {
                                    dst->present = 1;
                                    dst->bit_offset = bit_pos;
                                    dst->bit_size = (uint8_t)(size > 32 ? 32 : size);
                                    dst->logical_min = global.logical_min;
                                    dst->logical_max = global.logical_max;
                                }
                            } else if (global.usage_page == HID_USAGE_PAGE_SIMULATION) {
                                hid_field_t *dst = NULL;
                                if (usage == HID_USAGE_SIM_ACCEL && !raw_acc.present)
                                    dst = &raw_acc;
                                else if (usage == HID_USAGE_SIM_BRAKE && !raw_brk.present)
                                    dst = &raw_brk;

                                if (dst != NULL) {
                                    dst->present = 1;
                                    dst->bit_offset = bit_pos;
                                    dst->bit_size = (uint8_t)(size > 32 ? 32 : size);
                                    dst->logical_min = global.logical_min;
                                    dst->logical_max = global.logical_max;
                                }
                            } else if (global.usage_page == HID_USAGE_PAGE_BUTTON && size == 1) {
                                if (usage >= 1 && usage <= HID_MAX_BUTTONS) {
                                    uint8_t idx = (uint8_t)(usage - 1);
                                    out->btn_bit_offset[idx] = bit_pos;
                                    out->btn_present_mask |= (uint16_t)(1U << idx);
                                    if (usage > out->btn_count)
                                        out->btn_count = (uint8_t)usage;
                                }
                            } else if (global.usage_page == HID_USAGE_PAGE_CONSUMER && size == 1) {
                                hid_field_t *dst = NULL;
                                if (usage == HID_USAGE_AC_BACK && !out->ac_back.present)
                                    dst = &out->ac_back;
                                else if (usage == HID_USAGE_AC_HOME && !out->ac_home.present)
                                    dst = &out->ac_home;

                                if (dst != NULL) {
                                    dst->present = 1;
                                    dst->bit_offset = bit_pos;
                                    dst->bit_size = 1;
                                    dst->logical_min = 0;
                                    dst->logical_max = 1;
                                }
                            }

                            bit_pos = (uint16_t)(bit_pos + size);
                        }
                    } else {
                        bit_pos = (uint16_t)(bit_pos + (count * size));
                    }
                }
            }

            /* Clear local items after every Main item per USB HID 1.11 spec */
            local_usage_cnt = 0;
            usage_min = 0;
            usage_max = 0;
            has_usage_range = 0;
        }
    }

    /* Auto-detect sparse Android / 8BitDo / Bluetooth D-Input button layout (gaps at Btn 3 and Btn 6) */
    if (out->btn_profile != HID_BTN_PROFILE_PS2_ADAPTER &&
        out->btn_profile != HID_BTN_PROFILE_NINTENDO_DINPUT &&
        (out->btn_present_mask & 0x00FFU) == 0x00DBU) {
        out->btn_profile = HID_BTN_PROFILE_ANDROID_SPARSE;
    }

    /* Simulation Controls (Brake/Accelerator) take top priority for analog L2/R2 */
    if (raw_brk.present)
        hid_copy_bytes(&out->axes[HID_AXIS_LT], &raw_brk, sizeof(hid_field_t));
    if (raw_acc.present)
        hid_copy_bytes(&out->axes[HID_AXIS_RT], &raw_acc, sizeof(hid_field_t));

    /* Resolve right stick & analog triggers across Z/Rz, Rx/Ry, Slider/Dial conventions */
    if (raw_z.present && raw_rz.present && raw_rx.present && raw_ry.present) {
        int rx_matches_lx = (raw_rx.bit_size == out->axes[HID_AXIS_LX].bit_size &&
                             raw_rx.logical_min == out->axes[HID_AXIS_LX].logical_min);
        int z_matches_lx = (raw_z.bit_size == out->axes[HID_AXIS_LX].bit_size &&
                            raw_z.logical_min == out->axes[HID_AXIS_LX].logical_min);
        int rx_is_rstick;

        if (rx_matches_lx && !z_matches_lx)
            rx_is_rstick = 1;
        else if (z_matches_lx && !rx_matches_lx)
            rx_is_rstick = 0;
        else
            rx_is_rstick = (raw_rx.bit_offset < raw_z.bit_offset);

        if (rx_is_rstick) {
            hid_copy_bytes(&out->axes[HID_AXIS_RX], &raw_rx, sizeof(hid_field_t));
            hid_copy_bytes(&out->axes[HID_AXIS_RY], &raw_ry, sizeof(hid_field_t));
            if (!out->axes[HID_AXIS_LT].present)
                hid_copy_bytes(&out->axes[HID_AXIS_LT], &raw_z, sizeof(hid_field_t));
            if (!out->axes[HID_AXIS_RT].present)
                hid_copy_bytes(&out->axes[HID_AXIS_RT], &raw_rz, sizeof(hid_field_t));
        } else {
            /* PlayStation / DualSense / 8BitDo DInput convention: Z/Rz = Right Stick, Rx/Ry = L2/R2 */
            hid_copy_bytes(&out->axes[HID_AXIS_RX], &raw_z, sizeof(hid_field_t));
            hid_copy_bytes(&out->axes[HID_AXIS_RY], &raw_rz, sizeof(hid_field_t));
            if (!out->axes[HID_AXIS_LT].present)
                hid_copy_bytes(&out->axes[HID_AXIS_LT], &raw_rx, sizeof(hid_field_t));
            if (!out->axes[HID_AXIS_RT].present)
                hid_copy_bytes(&out->axes[HID_AXIS_RT], &raw_ry, sizeof(hid_field_t));
        }
    } else if (raw_rx.present && raw_ry.present) {
        hid_copy_bytes(&out->axes[HID_AXIS_RX], &raw_rx, sizeof(hid_field_t));
        hid_copy_bytes(&out->axes[HID_AXIS_RY], &raw_ry, sizeof(hid_field_t));
        if (!out->axes[HID_AXIS_LT].present && !out->axes[HID_AXIS_RT].present &&
            raw_z.present && !raw_rz.present) {
            /* Classic PC/Xbox DirectInput combined Z-axis triggers (> center = L2, < center = R2) */
            hid_copy_bytes(&out->axes[HID_AXIS_LT], &raw_z, sizeof(hid_field_t));
            out->z_split_trigger = 1;
        } else {
            if (!out->axes[HID_AXIS_LT].present && raw_z.present)
                hid_copy_bytes(&out->axes[HID_AXIS_LT], &raw_z, sizeof(hid_field_t));
            if (!out->axes[HID_AXIS_RT].present && raw_rz.present)
                hid_copy_bytes(&out->axes[HID_AXIS_RT], &raw_rz, sizeof(hid_field_t));
        }
    } else if (raw_z.present && raw_rz.present) {
        /* Standard DirectInput / Logitech / PS2-to-USB convention: Z/Rz = Right Stick */
        hid_copy_bytes(&out->axes[HID_AXIS_RX], &raw_z, sizeof(hid_field_t));
        hid_copy_bytes(&out->axes[HID_AXIS_RY], &raw_rz, sizeof(hid_field_t));
    } else if (raw_z.present && raw_ry.present) {
        hid_copy_bytes(&out->axes[HID_AXIS_RX], &raw_z, sizeof(hid_field_t));
        hid_copy_bytes(&out->axes[HID_AXIS_RY], &raw_ry, sizeof(hid_field_t));
    } else if (raw_rx.present && raw_rz.present) {
        hid_copy_bytes(&out->axes[HID_AXIS_RX], &raw_rx, sizeof(hid_field_t));
        hid_copy_bytes(&out->axes[HID_AXIS_RY], &raw_rz, sizeof(hid_field_t));
    } else if (raw_z.present && raw_slider.present) {
        hid_copy_bytes(&out->axes[HID_AXIS_RX], &raw_z, sizeof(hid_field_t));
        hid_copy_bytes(&out->axes[HID_AXIS_RY], &raw_slider, sizeof(hid_field_t));
    } else if (raw_slider.present && raw_dial.present) {
        hid_copy_bytes(&out->axes[HID_AXIS_RX], &raw_slider, sizeof(hid_field_t));
        hid_copy_bytes(&out->axes[HID_AXIS_RY], &raw_dial, sizeof(hid_field_t));
    }

    if (out->axes[HID_AXIS_LX].present || out->btn_count > 0 || out->hat.present ||
        out->dpad[HID_DPAD_UP].present || out->dpad[HID_DPAD_DOWN].present) {
        out->valid = 1;
        return 1;
    }

    return 0;
}

static void hid_apply_hat_span(int32_t hat_val, int32_t hat_min, int32_t hat_max, uint16_t *buttons)
{
    int32_t dir = hat_val - hat_min;
    int32_t span = hat_max - hat_min;

    if (span == 3) {
        /* 4-way hat switch: 0=N, 1=E, 2=S, 3=W */
        switch (dir) {
            case 0:
                *buttons |= DS2ButtonUp;
                break;
            case 1:
                *buttons |= DS2ButtonRight;
                break;
            case 2:
                *buttons |= DS2ButtonDown;
                break;
            case 3:
                *buttons |= DS2ButtonLeft;
                break;
            default:
                break;
        }
        return;
    }

    /* Standard 8-way hat switch: 0=N, 1=NE, 2=E, 3=SE, 4=S, 5=SW, 6=W, 7=NW */
    switch (dir) {
        case 0:
            *buttons |= DS2ButtonUp;
            break;
        case 1:
            *buttons |= DS2ButtonUp | DS2ButtonRight;
            break;
        case 2:
            *buttons |= DS2ButtonRight;
            break;
        case 3:
            *buttons |= DS2ButtonDown | DS2ButtonRight;
            break;
        case 4:
            *buttons |= DS2ButtonDown;
            break;
        case 5:
            *buttons |= DS2ButtonDown | DS2ButtonLeft;
            break;
        case 6:
            *buttons |= DS2ButtonLeft;
            break;
        case 7:
            *buttons |= DS2ButtonUp | DS2ButtonLeft;
            break;
        default:
            break;
    }
}

static void hid_apply_hat(int32_t hat_val, int32_t hat_min, uint16_t *buttons)
{
    hid_apply_hat_span(hat_val, hat_min, hat_min + 7, buttons);
}

static uint16_t hid_map_button_bit(uint8_t profile, uint8_t idx, uint8_t *is_home)
{
    static const uint16_t pc_dinput_map[16] = {
        DS2ButtonSquare,   /* Btn 1 */
        DS2ButtonCross,    /* Btn 2 */
        DS2ButtonCircle,   /* Btn 3 */
        DS2ButtonTriangle, /* Btn 4 */
        DS2ButtonL1,       /* Btn 5 */
        DS2ButtonR1,       /* Btn 6 */
        DS2ButtonL2,       /* Btn 7 */
        DS2ButtonR2,       /* Btn 8 */
        DS2ButtonSelect,   /* Btn 9 */
        DS2ButtonStart,    /* Btn 10 */
        DS2ButtonL3,       /* Btn 11 */
        DS2ButtonR3,       /* Btn 12 */
        0, 0, 0, 0         /* Btn 13 = Home */
    };
    static const uint16_t ps2_adapter_map[16] = {
        DS2ButtonTriangle, /* Btn 1 */
        DS2ButtonCircle,   /* Btn 2 */
        DS2ButtonCross,    /* Btn 3 */
        DS2ButtonSquare,   /* Btn 4 */
        DS2ButtonL2,       /* Btn 5 */
        DS2ButtonR2,       /* Btn 6 */
        DS2ButtonL1,       /* Btn 7 */
        DS2ButtonR1,       /* Btn 8 */
        DS2ButtonSelect,   /* Btn 9 */
        DS2ButtonStart,    /* Btn 10 */
        DS2ButtonL3,       /* Btn 11 */
        DS2ButtonR3,       /* Btn 12 */
        0, 0, 0, 0
    };
    static const uint16_t xbox_dinput_map[16] = {
        DS2ButtonCross,    /* Btn 1: A */
        DS2ButtonCircle,   /* Btn 2: B */
        DS2ButtonSquare,   /* Btn 3: X */
        DS2ButtonTriangle, /* Btn 4: Y */
        DS2ButtonL1,       /* Btn 5: LB */
        DS2ButtonR1,       /* Btn 6: RB */
        DS2ButtonSelect,   /* Btn 7: Back/View */
        DS2ButtonStart,    /* Btn 8: Start/Menu */
        DS2ButtonL3,       /* Btn 9: LS */
        DS2ButtonR3,       /* Btn 10: RS */
        DS2ButtonL2,       /* Btn 11: L2 digital fallback */
        DS2ButtonR2,       /* Btn 12: R2 digital fallback */
        0, 0, 0, 0         /* Btn 13 = Guide/Home */
    };
    static const uint16_t android_sparse_map[16] = {
        DS2ButtonCross,    /* Btn 1: A */
        DS2ButtonCircle,   /* Btn 2: B */
        0,                 /* Btn 3: unused gap */
        DS2ButtonSquare,   /* Btn 4: X */
        DS2ButtonTriangle, /* Btn 5: Y */
        0,                 /* Btn 6: unused gap */
        DS2ButtonL1,       /* Btn 7: L1 */
        DS2ButtonR1,       /* Btn 8: R1 */
        DS2ButtonL2,       /* Btn 9: L2 */
        DS2ButtonR2,       /* Btn 10: R2 */
        DS2ButtonSelect,   /* Btn 11: Select/Back */
        DS2ButtonStart,    /* Btn 12: Start */
        0,                 /* Btn 13: Mode/Home */
        DS2ButtonL3,       /* Btn 14: L3 */
        DS2ButtonR3,       /* Btn 15: R3 */
        0
    };
    static const uint16_t nintendo_dinput_map[16] = {
        DS2ButtonSquare,   /* Btn 1: Y */
        DS2ButtonCross,    /* Btn 2: B */
        DS2ButtonCircle,   /* Btn 3: A */
        DS2ButtonTriangle, /* Btn 4: X */
        DS2ButtonL1,       /* Btn 5: L */
        DS2ButtonR1,       /* Btn 6: R */
        DS2ButtonL2,       /* Btn 7: ZL */
        DS2ButtonR2,       /* Btn 8: ZR */
        DS2ButtonSelect,   /* Btn 9: Minus */
        DS2ButtonStart,    /* Btn 10: Plus */
        DS2ButtonL3,       /* Btn 11: L3 */
        DS2ButtonR3,       /* Btn 12: R3 */
        0, 0, 0, 0         /* Btn 13: Home */
    };

    if (idx >= HID_MAX_BUTTONS)
        return 0;

    if (idx == 12 && is_home != NULL)
        *is_home = 1;

    switch (profile) {
        case HID_BTN_PROFILE_PS2_ADAPTER:
            return ps2_adapter_map[idx];
        case HID_BTN_PROFILE_XBOX_DINPUT:
            return xbox_dinput_map[idx];
        case HID_BTN_PROFILE_ANDROID_SPARSE:
            return android_sparse_map[idx];
        case HID_BTN_PROFILE_NINTENDO_DINPUT:
            return nintendo_dinput_map[idx];
        default:
            return pc_dinput_map[idx];
    }
}

static void hid_fill_digital_pressures(uint16_t buttons, uint8_t l2_press, uint8_t r2_press, struct ds2report *out)
{
    out->nButtonState = (uint16_t)(~buttons);
    out->PressureUp = (buttons & DS2ButtonUp) ? 0xFF : 0x00;
    out->PressureDown = (buttons & DS2ButtonDown) ? 0xFF : 0x00;
    out->PressureLeft = (buttons & DS2ButtonLeft) ? 0xFF : 0x00;
    out->PressureRight = (buttons & DS2ButtonRight) ? 0xFF : 0x00;
    out->PressureTriangle = (buttons & DS2ButtonTriangle) ? 0xFF : 0x00;
    out->PressureCircle = (buttons & DS2ButtonCircle) ? 0xFF : 0x00;
    out->PressureCross = (buttons & DS2ButtonCross) ? 0xFF : 0x00;
    out->PressureSquare = (buttons & DS2ButtonSquare) ? 0xFF : 0x00;
    out->PressureL1 = (buttons & DS2ButtonL1) ? 0xFF : 0x00;
    out->PressureR1 = (buttons & DS2ButtonR1) ? 0xFF : 0x00;
    out->PressureL2 = l2_press;
    out->PressureR2 = r2_press;
}

int hid_gamepad_translate_ex(const hid_gamepad_layout_t *layout, const uint8_t *in, int len,
                             struct ds2report *out, uint8_t *home_button, uint8_t *report_slot)
{
    uint16_t buttons = 0;
    uint8_t lt = 0, rt = 0;
    uint8_t home = 0;
    uint8_t slot = 0;
    uint8_t i;

    if (layout == NULL || !layout->valid || in == NULL || out == NULL || len <= 0)
        return 0;

    if (layout->has_report_id) {
        if (in[0] == layout->report_id) {
            slot = 0;
        } else if (layout->has_secondary_report && in[0] == layout->secondary_report_id && report_slot != NULL) {
            slot = 1;
        } else {
            return 0;
        }
    }

    if (report_slot != NULL)
        *report_slot = slot;

    if (layout->hat.present) {
        int32_t hat = hid_extract_bits(in, len, layout->hat.bit_offset, layout->hat.bit_size, layout->hat.logical_min < 0);
        hid_apply_hat_span(hat, layout->hat.logical_min, layout->hat.logical_max, &buttons);
    }

    if (layout->dpad[HID_DPAD_UP].present &&
        hid_extract_bits(in, len, layout->dpad[HID_DPAD_UP].bit_offset, layout->dpad[HID_DPAD_UP].bit_size, 0))
        buttons |= DS2ButtonUp;
    if (layout->dpad[HID_DPAD_DOWN].present &&
        hid_extract_bits(in, len, layout->dpad[HID_DPAD_DOWN].bit_offset, layout->dpad[HID_DPAD_DOWN].bit_size, 0))
        buttons |= DS2ButtonDown;
    if (layout->dpad[HID_DPAD_RIGHT].present &&
        hid_extract_bits(in, len, layout->dpad[HID_DPAD_RIGHT].bit_offset, layout->dpad[HID_DPAD_RIGHT].bit_size, 0))
        buttons |= DS2ButtonRight;
    if (layout->dpad[HID_DPAD_LEFT].present &&
        hid_extract_bits(in, len, layout->dpad[HID_DPAD_LEFT].bit_offset, layout->dpad[HID_DPAD_LEFT].bit_size, 0))
        buttons |= DS2ButtonLeft;

    for (i = 0; i < layout->btn_count && i < HID_MAX_BUTTONS; i++) {
        if ((layout->btn_present_mask & (uint16_t)(1U << i)) == 0)
            continue;
        if (hid_extract_bits(in, len, layout->btn_bit_offset[i], 1, 0))
            buttons |= hid_map_button_bit(layout->btn_profile, i, &home);
    }

    if (layout->ac_back.present &&
        hid_extract_bits(in, len, layout->ac_back.bit_offset, 1, 0))
        buttons |= DS2ButtonSelect;
    if (layout->ac_home.present &&
        hid_extract_bits(in, len, layout->ac_home.bit_offset, 1, 0))
        home = 1;

    if (layout->z_split_trigger && layout->axes[HID_AXIS_LT].present) {
        int32_t z = hid_normalize_u8(&layout->axes[HID_AXIS_LT], in, len, 128);
        if (z > 140) {
            int32_t v = ((z - 128) * 255) / 127;
            lt = (uint8_t)(v > 255 ? 255 : v);
            buttons |= DS2ButtonL2;
        } else if (z < 116) {
            int32_t v = ((128 - z) * 255) / 128;
            rt = (uint8_t)(v > 255 ? 255 : v);
            buttons |= DS2ButtonR2;
        }
    } else {
        if (layout->axes[HID_AXIS_LT].present) {
            lt = hid_scale_trigger(&layout->axes[HID_AXIS_LT], in, len);
            if (lt > 16)
                buttons |= DS2ButtonL2;
        } else if (buttons & DS2ButtonL2) {
            lt = 0xFF;
        }

        if (layout->axes[HID_AXIS_RT].present) {
            rt = hid_scale_trigger(&layout->axes[HID_AXIS_RT], in, len);
            if (rt > 16)
                buttons |= DS2ButtonR2;
        } else if (buttons & DS2ButtonR2) {
            rt = 0xFF;
        }
    }

    if (home_button != NULL)
        *home_button = home;

    out->LeftStickX = hid_scale_axis(&layout->axes[HID_AXIS_LX], in, len);
    out->LeftStickY = hid_scale_axis(&layout->axes[HID_AXIS_LY], in, len);
    out->RightStickX = hid_scale_axis(&layout->axes[HID_AXIS_RX], in, len);
    out->RightStickY = hid_scale_axis(&layout->axes[HID_AXIS_RY], in, len);

    hid_fill_digital_pressures(buttons, lt, rt, out);
    return 1;
}

int hid_gamepad_translate(const hid_gamepad_layout_t *layout, const uint8_t *in, int len, struct ds2report *out)
{
    return hid_gamepad_translate_ex(layout, in, len, out, NULL, NULL);
}

/*
 * Parse a Bluetooth SDP Data Element header at sdp[pos..end].
 * Writes element type (0..8), payload start offset, and payload byte length.
 * Returns 1 if element fits completely within [pos..end], 0 on malformed/truncated data.
 */
static int bt_sdp_read_elem(const uint8_t *sdp, int pos, int end,
                            uint8_t *type_out, int *val_pos_out, int *val_len_out)
{
    uint8_t hdr, type, sz_desc;
    int hdr_len = 1;
    uint32_t vlen = 0;

    if (pos < 0 || pos >= end)
        return 0;

    hdr = sdp[pos];
    type = (uint8_t)(hdr >> 3);
    sz_desc = (uint8_t)(hdr & 0x07);

    if (type == 0) {
        vlen = 0;
    } else if (sz_desc <= 4) {
        static const uint8_t fixed_sizes[5] = {1, 2, 4, 8, 16};
        vlen = fixed_sizes[sz_desc];
    } else if (sz_desc == 5) {
        if (pos + 2 > end)
            return 0;
        hdr_len = 2;
        vlen = sdp[pos + 1];
    } else if (sz_desc == 6) {
        if (pos + 3 > end)
            return 0;
        hdr_len = 3;
        vlen = ((uint32_t)sdp[pos + 1] << 8) | sdp[pos + 2];
    } else {
        if (pos + 5 > end)
            return 0;
        hdr_len = 5;
        vlen = ((uint32_t)sdp[pos + 1] << 24) | ((uint32_t)sdp[pos + 2] << 16) |
               ((uint32_t)sdp[pos + 3] << 8) | sdp[pos + 4];
    }

    if (vlen > (uint32_t)(end - (pos + hdr_len)))
        return 0;

    *type_out = type;
    *val_pos_out = pos + hdr_len;
    *val_len_out = (int)vlen;
    return 1;
}

int bt_sdp_extract_hid_descriptor(const uint8_t *sdp_data, int sdp_len,
                                  const uint8_t **desc_out, int *desc_len_out)
{
    int stack_pos[8];
    int stack_end[8];
    int sp = 0;

    if (sdp_data == NULL || sdp_len < 6 || desc_out == NULL || desc_len_out == NULL)
        return 0;

    *desc_out = NULL;
    *desc_len_out = 0;

    stack_pos[0] = 0;
    stack_end[0] = sdp_len;
    sp = 1;

    while (sp > 0) {
        int pos = stack_pos[sp - 1];
        int end = stack_end[sp - 1];
        uint8_t type;
        int vpos, vlen;

        if (pos >= end) {
            sp--;
            continue;
        }

        if (!bt_sdp_read_elem(sdp_data, pos, end, &type, &vpos, &vlen)) {
            sp--;
            continue;
        }

        stack_pos[sp - 1] = vpos + vlen;

        /* Match (uint8 0x22, Text/String(descriptor)) pair inside HIDDescriptorList DES */
        if (type == 1 && vlen == 1 && sdp_data[vpos] == 0x22) {
            uint8_t next_type;
            int next_vpos, next_vlen;
            if (bt_sdp_read_elem(sdp_data, vpos + vlen, end, &next_type, &next_vpos, &next_vlen) &&
                next_type == 4 && next_vlen >= 10) {
                *desc_out = sdp_data + next_vpos;
                *desc_len_out = next_vlen;
                return 1;
            }
        } else if ((type == 6 || type == 7) && sp < 8) {
            /* Descend into Data Element Sequence / Alternative */
            stack_pos[sp] = vpos;
            stack_end[sp] = vpos + vlen;
            sp++;
        }
    }

    return 0;
}

int dualsense_usb_translate(const uint8_t *in, int len, struct ds2report *out, uint8_t *ps_button)
{
    uint16_t buttons = 0;

    if (in == NULL || len < 11 || in[0] != 0x01)
        return 0;

    hid_apply_hat(in[8] & 0x0F, 0, &buttons);

    if (in[8] & 0x10)
        buttons |= DS2ButtonSquare;
    if (in[8] & 0x20)
        buttons |= DS2ButtonCross;
    if (in[8] & 0x40)
        buttons |= DS2ButtonCircle;
    if (in[8] & 0x80)
        buttons |= DS2ButtonTriangle;

    if (in[9] & 0x01)
        buttons |= DS2ButtonL1;
    if (in[9] & 0x02)
        buttons |= DS2ButtonR1;
    if ((in[9] & 0x04) || in[5] > 0)
        buttons |= DS2ButtonL2;
    if ((in[9] & 0x08) || in[6] > 0)
        buttons |= DS2ButtonR2;
    if (in[9] & 0x10)
        buttons |= DS2ButtonSelect;
    if (in[9] & 0x20)
        buttons |= DS2ButtonStart;
    if (in[9] & 0x40)
        buttons |= DS2ButtonL3;
    if (in[9] & 0x80)
        buttons |= DS2ButtonR3;

    if (ps_button != NULL)
        *ps_button = (in[10] & 0x01) ? 1 : 0;

    out->LeftStickX = in[1];
    out->LeftStickY = in[2];
    out->RightStickX = in[3];
    out->RightStickY = in[4];

    hid_fill_digital_pressures(buttons, in[5], in[6], out);
    return 1;
}

int dualsense_bt_translate(const uint8_t *in, int len, struct ds2report *out, uint8_t *ps_button)
{
    uint16_t buttons = 0;
    uint8_t b_hat, b_btn, b_ps, l2, r2;

    if (in == NULL || out == NULL || len < 10)
        return 0;

    if (in[0] == 0x31 && len >= 12) {
        /* Full BT report 0x31: byte 1 is BT header, bytes 2.. match USB 0x01 payload */
        out->LeftStickX = in[2];
        out->LeftStickY = in[3];
        out->RightStickX = in[4];
        out->RightStickY = in[5];
        l2 = in[6];
        r2 = in[7];
        b_hat = in[9];
        b_btn = in[10];
        b_ps = in[11];
    } else if (in[0] == 0x01 && len >= 10) {
        /* Short BT report 0x01 (default before feature 0x05 request) */
        out->LeftStickX = in[1];
        out->LeftStickY = in[2];
        out->RightStickX = in[3];
        out->RightStickY = in[4];
        b_hat = in[5];
        b_btn = in[6];
        b_ps = in[7];
        l2 = in[8];
        r2 = in[9];
    } else {
        return 0;
    }

    hid_apply_hat(b_hat & 0x0F, 0, &buttons);
    if (b_hat & 0x10) buttons |= DS2ButtonSquare;
    if (b_hat & 0x20) buttons |= DS2ButtonCross;
    if (b_hat & 0x40) buttons |= DS2ButtonCircle;
    if (b_hat & 0x80) buttons |= DS2ButtonTriangle;

    if (b_btn & 0x01) buttons |= DS2ButtonL1;
    if (b_btn & 0x02) buttons |= DS2ButtonR1;
    if ((b_btn & 0x04) || l2 > 0) buttons |= DS2ButtonL2;
    if ((b_btn & 0x08) || r2 > 0) buttons |= DS2ButtonR2;
    if (b_btn & 0x10) buttons |= DS2ButtonSelect;
    if (b_btn & 0x20) buttons |= DS2ButtonStart;
    if (b_btn & 0x40) buttons |= DS2ButtonL3;
    if (b_btn & 0x80) buttons |= DS2ButtonR3;

    if (ps_button != NULL)
        *ps_button = (b_ps & 0x01) ? 1 : 0;

    hid_fill_digital_pressures(buttons, l2, r2, out);
    return 1;
}

int xbox_bt_translate(const uint8_t *in, int len, struct ds2report *out, uint8_t *guide_button)
{
    uint16_t buttons = 0;
    uint16_t lt, rt;
    uint8_t l2, r2;

    if (in == NULL || out == NULL || len < 2)
        return 0;

    if (in[0] == 0x02) {
        if (guide_button != NULL)
            *guide_button = (in[1] & 0x01) ? 1 : 0;
        return 0;
    }

    if (in[0] != 0x01 || len < 16)
        return 0;

    /* 16-bit unsigned LE sticks (0..65535 -> high byte 0..255) */
    out->LeftStickX = in[2];
    out->LeftStickY = in[4];
    out->RightStickX = in[6];
    out->RightStickY = in[8];

    lt = (uint16_t)in[9] | ((uint16_t)in[10] << 8);
    rt = (uint16_t)in[11] | ((uint16_t)in[12] << 8);
    l2 = (lt > 0x3FF) ? 0xFF : (uint8_t)(lt >> 2);
    r2 = (rt > 0x3FF) ? 0xFF : (uint8_t)(rt >> 2);

    /* 1-based hat: 0=released, 1=N..8=NW */
    if (in[13] >= 1 && in[13] <= 8)
        hid_apply_hat((int32_t)in[13] - 1, 0, &buttons);

    if (len >= 17) {
        /* Xbox One S FW 4.8+ / 17-byte BT Classic report */
        if (in[14] & 0x01) buttons |= DS2ButtonCross;    /* A */
        if (in[14] & 0x02) buttons |= DS2ButtonCircle;   /* B */
        if (in[14] & 0x08) buttons |= DS2ButtonSquare;   /* X */
        if (in[14] & 0x10) buttons |= DS2ButtonTriangle; /* Y */
        if (in[14] & 0x40) buttons |= DS2ButtonL1;       /* LB */
        if (in[14] & 0x80) buttons |= DS2ButtonR1;       /* RB */

        if ((in[15] & 0x04) || (in[16] & 0x01)) buttons |= DS2ButtonSelect; /* View / Back */
        if (in[15] & 0x08) buttons |= DS2ButtonStart; /* Menu */
        if (in[15] & 0x20) buttons |= DS2ButtonL3;
        if (in[15] & 0x40) buttons |= DS2ButtonR3;
        if (guide_button != NULL)
            *guide_button = (in[15] & 0x10) ? 1 : 0;
    } else {
        /* Xbox One S FW 3.x / 16-byte BT Classic report */
        if (in[14] & 0x01) buttons |= DS2ButtonCross;    /* A */
        if (in[14] & 0x02) buttons |= DS2ButtonCircle;   /* B */
        if (in[14] & 0x04) buttons |= DS2ButtonSquare;   /* X */
        if (in[14] & 0x08) buttons |= DS2ButtonTriangle; /* Y */
        if (in[14] & 0x10) buttons |= DS2ButtonL1;       /* LB */
        if (in[14] & 0x20) buttons |= DS2ButtonR1;       /* RB */
        if (in[14] & 0x40) buttons |= DS2ButtonSelect;   /* View */
        if (in[14] & 0x80) buttons |= DS2ButtonStart;    /* Menu */

        if (in[15] & 0x01) buttons |= DS2ButtonL3;
        if (in[15] & 0x02) buttons |= DS2ButtonR3;
        if (guide_button != NULL)
            *guide_button = 0;
    }

    if (l2 > 0) buttons |= DS2ButtonL2;
    if (r2 > 0) buttons |= DS2ButtonR2;

    hid_fill_digital_pressures(buttons, l2, r2, out);
    return 1;
}

int bt_hid_generic_translate(const uint8_t *in, int len, struct ds2report *out)
{
    uint16_t buttons = 0;
    uint8_t l2 = 0, r2 = 0;

    if (in == NULL || out == NULL || len < 8)
        return 0;

    if (in[0] == 0x03 && len >= 10) {
        /* 8BitDo D-Input / Android BT Classic Report ID 0x03 */
        hid_apply_hat(in[1] & 0x0F, 0, &buttons);
        out->LeftStickX = in[2];
        out->LeftStickY = in[3];
        out->RightStickX = in[4];
        out->RightStickY = in[5];
        r2 = in[6];
        l2 = in[7];

        if (in[8] & 0x01) buttons |= DS2ButtonCircle;   /* A (East / Circle) */
        if (in[8] & 0x02) buttons |= DS2ButtonCross;    /* B (South / Cross) */
        if (in[8] & 0x08) buttons |= DS2ButtonTriangle; /* X (North / Triangle) */
        if (in[8] & 0x10) buttons |= DS2ButtonSquare;   /* Y (West / Square) */
        if (in[8] & 0x40) buttons |= DS2ButtonL1;
        if (in[8] & 0x80) buttons |= DS2ButtonR1;

        if ((in[9] & 0x01) || l2 > 0) buttons |= DS2ButtonL2;
        if ((in[9] & 0x02) || r2 > 0) buttons |= DS2ButtonR2;
        if (in[9] & 0x04) buttons |= DS2ButtonSelect;
        if (in[9] & 0x08) buttons |= DS2ButtonStart;
        if (in[9] & 0x20) buttons |= DS2ButtonL3;
        if (in[9] & 0x40) buttons |= DS2ButtonR3;

        if ((buttons & DS2ButtonL2) && l2 == 0) l2 = 0xFF;
        if ((buttons & DS2ButtonR2) && r2 == 0) r2 = 0xFF;
    } else if (in[0] == 0x3F && len >= 12) {
        /* Nintendo Switch Pro / Joy-Con simple HID BT report 0x3F */
        if (in[1] & 0x01) buttons |= DS2ButtonCross;    /* B (South) */
        if (in[1] & 0x02) buttons |= DS2ButtonCircle;   /* A (East) */
        if (in[1] & 0x04) buttons |= DS2ButtonSquare;   /* Y (West) */
        if (in[1] & 0x08) buttons |= DS2ButtonTriangle; /* X (North) */
        if (in[1] & 0x10) buttons |= DS2ButtonL1;
        if (in[1] & 0x20) buttons |= DS2ButtonR1;
        if (in[1] & 0x40) { buttons |= DS2ButtonL2; l2 = 0xFF; }
        if (in[1] & 0x80) { buttons |= DS2ButtonR2; r2 = 0xFF; }

        if (in[2] & 0x01) buttons |= DS2ButtonSelect;   /* Minus */
        if (in[2] & 0x02) buttons |= DS2ButtonStart;    /* Plus */
        if (in[2] & 0x04) buttons |= DS2ButtonL3;
        if (in[2] & 0x08) buttons |= DS2ButtonR3;

        hid_apply_hat(in[3] & 0x0F, 0, &buttons);
        out->LeftStickX = in[5];
        out->LeftStickY = in[7];
        out->RightStickX = in[9];
        out->RightStickY = in[11];
    } else if (in[0] == 0x30 && len >= 12) {
        /* Nintendo Switch Pro standard full BT report 0x30 (12-bit packed sticks at bytes 6..11) */
        uint16_t lx12 = (uint16_t)in[6] | (((uint16_t)(in[7] & 0x0F)) << 8);
        uint16_t ly12 = ((uint16_t)(in[7] >> 4)) | (((uint16_t)in[8]) << 4);
        uint16_t rx12 = (uint16_t)in[9] | (((uint16_t)(in[10] & 0x0F)) << 8);
        uint16_t ry12 = ((uint16_t)(in[10] >> 4)) | (((uint16_t)in[11]) << 4);

        if (in[3] & 0x01) buttons |= DS2ButtonSquare;   /* Y */
        if (in[3] & 0x02) buttons |= DS2ButtonTriangle; /* X */
        if (in[3] & 0x04) buttons |= DS2ButtonCross;    /* B */
        if (in[3] & 0x08) buttons |= DS2ButtonCircle;   /* A */
        if (in[3] & 0x40) buttons |= DS2ButtonR1;
        if (in[3] & 0x80) { buttons |= DS2ButtonR2; r2 = 0xFF; }

        if (in[4] & 0x01) buttons |= DS2ButtonSelect;   /* Minus */
        if (in[4] & 0x02) buttons |= DS2ButtonStart;    /* Plus */
        if (in[4] & 0x04) buttons |= DS2ButtonR3;
        if (in[4] & 0x08) buttons |= DS2ButtonL3;

        if (in[5] & 0x01) buttons |= DS2ButtonDown;
        if (in[5] & 0x02) buttons |= DS2ButtonUp;
        if (in[5] & 0x04) buttons |= DS2ButtonRight;
        if (in[5] & 0x08) buttons |= DS2ButtonLeft;
        if (in[5] & 0x40) buttons |= DS2ButtonL1;
        if (in[5] & 0x80) { buttons |= DS2ButtonL2; l2 = 0xFF; }

        out->LeftStickX = (uint8_t)(lx12 >> 4);
        out->LeftStickY = (uint8_t)(255 - (ly12 >> 4));
        out->RightStickX = (uint8_t)(rx12 >> 4);
        out->RightStickY = (uint8_t)(255 - (ry12 >> 4));
    } else {
        /* Standard Android / Generic BT Classic HID Gamepad (Report ID 0x01 / 0x02 / default) */
        out->LeftStickX = in[1];
        out->LeftStickY = in[2];
        out->RightStickX = in[3];
        out->RightStickY = in[4];

        hid_apply_hat(in[5] & 0x0F, 0, &buttons);
        if (in[5] & 0x10) buttons |= DS2ButtonSquare;
        if (in[5] & 0x20) buttons |= DS2ButtonCross;
        if (in[5] & 0x40) buttons |= DS2ButtonCircle;
        if (in[5] & 0x80) buttons |= DS2ButtonTriangle;

        if (in[6] & 0x01) buttons |= DS2ButtonL1;
        if (in[6] & 0x02) buttons |= DS2ButtonR1;
        if (in[6] & 0x04) buttons |= DS2ButtonL2;
        if (in[6] & 0x08) buttons |= DS2ButtonR2;
        if (in[6] & 0x10) buttons |= DS2ButtonSelect;
        if (in[6] & 0x20) buttons |= DS2ButtonStart;
        if (in[6] & 0x40) buttons |= DS2ButtonL3;
        if (in[6] & 0x80) buttons |= DS2ButtonR3;

        if (len >= 9) {
            l2 = in[7];
            r2 = in[8];
            if (l2 > 0) buttons |= DS2ButtonL2;
            if (r2 > 0) buttons |= DS2ButtonR2;
        }
        if ((buttons & DS2ButtonL2) && l2 == 0) l2 = 0xFF;
        if ((buttons & DS2ButtonR2) && r2 == 0) r2 = 0xFF;
    }

    hid_fill_digital_pressures(buttons, l2, r2, out);
    return 1;
}
