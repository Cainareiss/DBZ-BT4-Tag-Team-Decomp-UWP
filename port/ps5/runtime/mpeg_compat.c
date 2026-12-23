/*
 * Native CPU implementations of the 16 MPEG motion-compensation entries in
 * D_002E7788 and D_002E77A8 of the original SLUS_219.78.
 *
 * llvm-objdump at 0x29f2f8..0x29ffdc shows 2x2 groups of 384-byte blocks
 * (Y[16][16], Cb[8][8], Cr[8][8]). The X neighbour is +384; the Y
 * neighbour is +768. The original MMI code writes signed 16-bit prediction
 * samples into Y and Cb/Cr scratch planes, with rounded half-pixel
 * interpolation and rounded averaging of a second prediction.
 *
 * The R5900 dispatcher passes source/destination/x in $a1/$a2/$a3 and
 * row_stride/first_rows/tail_rows in $a7/$v1/$at. Native C cannot receive
 * that private register convention, so these functions use explicit C
 * arguments in that order: motion, source, destination, x, first_rows,
 * tail_rows, row_stride. A future native caller must use this C signature.
 *
 * The current PS5 movie path (port/src/plat_movie.c) decodes I pictures
 * through Mpeg2_Next and does not dispatch through these old tables.
 */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    MB_BYTES = 384,
    CHROMA_PLANE_BYTES = 64,
    CHROMA_DST_PLANE_SAMPLES = 64,
    MC_X = 1,
    MC_Y = 2,
    MC_AVG = 4
};

static const uint8_t *source_row(const uint8_t *src, int row, int first,
                                 int step, int chroma)
{
    if (row < first)
        return src + row * step;
    /* The PS2 loops add +512 after a luma plane and +704 after a chroma
     * plane. Together with the consumed rows, this reaches the lower MB. */
    return src + first * step + (chroma ? 704 : 512) + (row - first) * step;
}

static unsigned sample(const uint8_t *src, int row, int col, int first,
                       int step, int chroma, int plane)
{
    const int width = chroma ? 8 : 16;
    const uint8_t *p = source_row(src, row, first, step, chroma);
    if (plane)
        p += CHROMA_PLANE_BYTES;
    if (col >= width) {
        p += MB_BYTES;
        col -= width;
    }
    return p[col];
}

static uint16_t average_like_mmi(uint16_t old, unsigned predicted)
{
    /* paddh wraps at 16 bits; pcgth|pceqh adds one to nonnegative sums;
     * psrlh is a logical shift. For normal samples this is (a+b+1)/2. */
    const uint16_t sum = (uint16_t)(old + predicted);
    const unsigned round = (int16_t)sum >= 0 ? 1u : 0u;
    return (uint16_t)((uint16_t)(sum + round) >> 1);
}

static void predict(const uint8_t *src, int16_t *dst, int x, int first,
                    int tail, int step, int chroma, int mode)
{
    const int width = chroma ? 8 : 16;
    const int planes = chroma ? 2 : 1;
    if (!src || !dst || x < 0 || x >= width || first < 0 ||
        first > width || tail < 0 || tail > width ||
        (step != width && step != width * 2))
        abort();
    const int rows = first + tail;
    if (rows <= 0 || rows > width)
        abort();

    for (int plane = 0; plane < planes; ++plane) {
        int16_t *out = dst + (plane ? CHROMA_DST_PLANE_SAMPLES : 0);
        for (int row = 0; row < rows; ++row) {
            for (int col = 0; col < width; ++col) {
                const int sx = x + col;
                const unsigned a = sample(src, row, sx, first, step, chroma, plane);
                unsigned value = a;
                if ((mode & (MC_X | MC_Y)) == MC_X) {
                    const unsigned b = sample(src, row, sx + 1, first, step, chroma, plane);
                    value = (a + b + 1u) >> 1;
                } else if ((mode & (MC_X | MC_Y)) == MC_Y) {
                    const unsigned c = sample(src, row + 1, sx, first, step, chroma, plane);
                    value = (a + c + 1u) >> 1;
                } else if ((mode & (MC_X | MC_Y)) == (MC_X | MC_Y)) {
                    const unsigned b = sample(src, row, sx + 1, first, step, chroma, plane);
                    const unsigned c = sample(src, row + 1, sx, first, step, chroma, plane);
                    const unsigned d = sample(src, row + 1, sx + 1, first, step, chroma, plane);
                    value = (a + b + c + d + 2u) >> 2;
                }
                const unsigned index = (unsigned)row * (unsigned)width + (unsigned)col;
                out[index] = (int16_t)((mode & MC_AVG) ?
                    average_like_mmi((uint16_t)out[index], value) : value);
            }
        }
    }
}

#define MC_ARGS void *motion, const uint8_t *src, int16_t *dst, int x, \
                int first_rows, int tail_rows, int row_stride
#define DECLARE(name) void name(MC_ARGS);
DECLARE(func_0029F2F8)
DECLARE(func_0029F370)
DECLARE(func_0029F408)
DECLARE(func_0029F4C0)
DECLARE(func_0029F590)
DECLARE(func_0029F640)
DECLARE(func_0029F6F8)
DECLARE(func_0029F7F0)
DECLARE(func_0029F8F0)
DECLARE(func_0029F990)
DECLARE(func_0029FA40)
DECLARE(func_0029FB20)
DECLARE(func_0029FC08)
DECLARE(func_0029FCE0)
DECLARE(func_0029FDB0)
DECLARE(func_0029FED0)
#undef DECLARE

#define DEFINE(name, chroma, mode) \
    void name(MC_ARGS) { \
        (void)motion; \
        predict(src, dst, x, first_rows, tail_rows, row_stride, chroma, mode); \
    }
DEFINE(func_0029F2F8, 0, 0)
DEFINE(func_0029F370, 1, 0)
DEFINE(func_0029F408, 0, MC_X)
DEFINE(func_0029F4C0, 1, MC_X)
DEFINE(func_0029F590, 0, MC_Y)
DEFINE(func_0029F640, 1, MC_Y)
DEFINE(func_0029F6F8, 0, MC_X | MC_Y)
DEFINE(func_0029F7F0, 1, MC_X | MC_Y)
DEFINE(func_0029F8F0, 0, MC_AVG)
DEFINE(func_0029F990, 1, MC_AVG)
DEFINE(func_0029FA40, 0, MC_AVG | MC_X)
DEFINE(func_0029FB20, 1, MC_AVG | MC_X)
DEFINE(func_0029FC08, 0, MC_AVG | MC_Y)
DEFINE(func_0029FCE0, 1, MC_AVG | MC_Y)
DEFINE(func_0029FDB0, 0, MC_AVG | MC_X | MC_Y)
DEFINE(func_0029FED0, 1, MC_AVG | MC_X | MC_Y)
#undef DEFINE
#undef MC_ARGS

/*
 * Extension callbacks in D_002FAA08. The PS2 versions consume bits through
 * IPU_CMD/IPU_CTRL (0x10002000/0x10002010). Here a bounded bit reader takes
 * the corresponding elementary-stream span from Mpeg2's software demuxer.
 * The functions retain a native C ABI, not the R5900 register ABI.
 */
typedef struct MpegCompatState MpegCompatState;
typedef struct ExtensionBits {
    const uint8_t *data;
    size_t bytes;
    size_t bit;
    int invalid;
} ExtensionBits;

struct MpegCompatState {
    int sequence_seen, display_seen, picture_seen;
    unsigned profile_level, progressive_sequence, chroma_format;
    unsigned width_extension, height_extension, bitrate_extension;
    unsigned vbv_extension, low_delay, frame_rate_n, frame_rate_d;
    unsigned video_format, color_description, color_primaries;
    unsigned transfer_characteristics, matrix_coefficients;
    unsigned display_width, display_height;
    uint8_t matrix[4][64];
    unsigned matrix_mask;
    unsigned copyright_flag, copyright_identifier, original_or_copy;
    unsigned copyright_number[3];
    unsigned center_count;
    int16_t center_x[3], center_y[3];
    unsigned f_code[4], dc_precision, picture_structure;
    unsigned top_field_first, frame_pred_frame_dct, concealment_vectors;
    unsigned q_scale_type, intra_vlc_format, alternate_scan;
    unsigned repeat_first_field, chroma_420_type, progressive_frame;
    unsigned composite_display, v_axis, field_sequence;
    unsigned sub_carrier, burst_amplitude, sub_carrier_phase;
    int rejected;
};

static struct {
    void *mpeg;
    void *callback;
    void *userdata;
} sErrorCallback;

typedef int (*MpegErrorCallback)(void *mpeg, void *detail, void *userdata);

void *MpegCompat_SetErrorCallback(void *mpeg, void *callback, void *userdata);
void MpegCompat_ClearErrorCallback(void *mpeg);
void MpegCompat_ReportError(const char *message);
MpegCompatState *MpegCompat_Create(void);
void MpegCompat_Destroy(MpegCompatState *state);
void MpegCompat_ResetSequence(MpegCompatState *state);
int MpegCompat_ParseExtension(MpegCompatState *state, const uint8_t *data, size_t bytes);
int MpegCompat_GetSequence(const MpegCompatState *state, int *width_ext,
                           int *height_ext, int *progressive, int *chroma);
int MpegCompat_GetDisplay(const MpegCompatState *state, int *matrix_coefficient);
int MpegCompat_GetPictureCoding(const MpegCompatState *state, int *dc_precision,
                                int *picture_structure, int *frame_pred,
                                int *q_scale, int *intra_vlc, int *alt_scan);
const uint8_t *MpegCompat_GetMatrix(const MpegCompatState *state, unsigned which);

void *MpegCompat_SetErrorCallback(void *mpeg, void *callback, void *userdata)
{
    void *previous = sErrorCallback.mpeg == mpeg ? sErrorCallback.callback : NULL;
    sErrorCallback.mpeg = mpeg;
    sErrorCallback.callback = callback;
    sErrorCallback.userdata = userdata;
    return previous;
}

void MpegCompat_ClearErrorCallback(void *mpeg)
{
    if (sErrorCallback.mpeg == mpeg)
        memset(&sErrorCallback, 0, sizeof(sErrorCallback));
}

void MpegCompat_ReportError(const char *message)
{
    if (!message) message = "Unknown MPEG error";
    fprintf(stderr, "[MPEG ERROR]%s\n", message);
    if (sErrorCallback.callback) {
        MpegErrorCallback cb = (MpegErrorCallback)sErrorCallback.callback;
        (void)cb(sErrorCallback.mpeg, (void *)message, sErrorCallback.userdata);
    }
}

MpegCompatState *MpegCompat_Create(void)
{
    MpegCompatState *s = calloc(1, sizeof(*s));
    if (s) s->picture_structure = 3;
    return s;
}

void MpegCompat_Destroy(MpegCompatState *state)
{
    free(state);
}

void MpegCompat_ResetSequence(MpegCompatState *state)
{
    if (!state) return;
    memset(state, 0, sizeof(*state));
    state->picture_structure = 3;
}

static uint32_t take(ExtensionBits *b, unsigned n)
{
    uint32_t value = 0;
    if (n > 32 || b->bytes > SIZE_MAX / 8 ||
        b->bit > b->bytes * 8 || n > b->bytes * 8 - b->bit) {
        b->invalid = 1;
        return 0;
    }
    for (unsigned i = 0; i < n; ++i, ++b->bit)
        value = (value << 1) |
                ((b->data[b->bit >> 3] >> (7 - (b->bit & 7))) & 1u);
    return value;
}

static int require_marker(ExtensionBits *b)
{
    if (take(b, 1) != 1) {
        b->invalid = 1;
        return 0;
    }
    return 1;
}

static const uint8_t kMpegZigzag[64] = {
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14,
    21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
    30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60,
    61, 54, 47, 55, 62, 63
};

/* PS2 0x2A09D8: sequence extension (extension_start_code_identifier 1). */
static void parse_sequence(MpegCompatState *s, ExtensionBits *b)
{
    s->profile_level = take(b, 8);
    s->progressive_sequence = take(b, 1);
    s->chroma_format = take(b, 2);
    s->width_extension = take(b, 2);
    s->height_extension = take(b, 2);
    s->bitrate_extension = take(b, 12);
    require_marker(b);
    s->vbv_extension = take(b, 8);
    s->low_delay = take(b, 1);
    s->frame_rate_n = take(b, 2);
    s->frame_rate_d = take(b, 5);
    if (!b->invalid) s->sequence_seen = 1;
}

/* PS2 0x2A11E8: sequence display extension (identifier 2). */
static void parse_display(MpegCompatState *s, ExtensionBits *b)
{
    s->video_format = take(b, 3);
    s->color_description = take(b, 1);
    if (s->color_description) {
        s->color_primaries = take(b, 8);
        s->transfer_characteristics = take(b, 8);
        s->matrix_coefficients = take(b, 8);
    }
    s->display_width = take(b, 14);
    require_marker(b);
    s->display_height = take(b, 14);
    if (!b->invalid) s->display_seen = 1;
}

/* PS2 0x2A0B18: four MPEG-2 quantizer matrices (identifier 3). */
static void parse_quant_matrices(MpegCompatState *s, ExtensionBits *b)
{
    for (unsigned matrix = 0; matrix < 4; ++matrix) {
        if (!take(b, 1)) continue;
        for (unsigned i = 0; i < 64; ++i)
            s->matrix[matrix][kMpegZigzag[i]] = (uint8_t)take(b, 8);
        if (!b->invalid) s->matrix_mask |= 1u << matrix;
    }
}

/* PS2 0x2A1278: copyright extension (identifier 4). */
static void parse_copyright(MpegCompatState *s, ExtensionBits *b)
{
    s->copyright_flag = take(b, 1);
    s->copyright_identifier = take(b, 8);
    s->original_or_copy = take(b, 1);
    (void)take(b, 7);
    require_marker(b);
    s->copyright_number[0] = take(b, 20);
    require_marker(b);
    s->copyright_number[1] = take(b, 22);
    require_marker(b);
    s->copyright_number[2] = take(b, 22);
}

/* PS2 0x2A1310: picture display extension (identifier 7). */
static void parse_picture_display(MpegCompatState *s, ExtensionBits *b)
{
    unsigned count;
    if (s->progressive_sequence)
        count = s->repeat_first_field ? (s->top_field_first ? 3u : 2u) : 1u;
    else
        count = s->picture_structure == 3 ?
                (s->repeat_first_field ? 3u : 2u) : 1u;
    s->center_count = count;
    for (unsigned i = 0; i < count; ++i) {
        s->center_x[i] = (int16_t)take(b, 16);
        require_marker(b);
        s->center_y[i] = (int16_t)take(b, 16);
        require_marker(b);
    }
}

/* PS2 0x2A0C20: picture coding extension (identifier 8). */
static void parse_picture_coding(MpegCompatState *s, ExtensionBits *b)
{
    for (unsigned i = 0; i < 4; ++i)
        s->f_code[i] = take(b, 4);
    s->dc_precision = take(b, 2);
    s->picture_structure = take(b, 2);
    s->top_field_first = take(b, 1);
    s->frame_pred_frame_dct = take(b, 1);
    s->concealment_vectors = take(b, 1);
    s->q_scale_type = take(b, 1);
    s->intra_vlc_format = take(b, 1);
    s->alternate_scan = take(b, 1);
    s->repeat_first_field = take(b, 1);
    s->chroma_420_type = take(b, 1);
    s->progressive_frame = take(b, 1);
    s->composite_display = take(b, 1);
    if (s->composite_display) {
        s->v_axis = take(b, 1);
        s->field_sequence = take(b, 3);
        s->sub_carrier = take(b, 1);
        s->burst_amplitude = take(b, 7);
        s->sub_carrier_phase = take(b, 8);
    }
    if (!b->invalid && s->picture_structure != 0)
        s->picture_seen = 1;
    else
        b->invalid = 1;
}

typedef void (*ParseExtensionFn)(MpegCompatState *, ExtensionBits *);
static int parse_id(MpegCompatState *s, const uint8_t *data, size_t bytes,
                    unsigned expected, ParseExtensionFn parse)
{
    ExtensionBits bits = { data, bytes, 0, 0 };
    if (!s || !data || !bytes || take(&bits, 4) != expected) {
        MpegCompat_ReportError("invalid MPEG extension identifier");
        return -1;
    }
    parse(s, &bits);
    if (bits.invalid) {
        MpegCompat_ReportError("truncated or invalid MPEG extension payload");
        return -1;
    }
    return 0;
}

#define EXT_ARGS MpegCompatState *state, const uint8_t *data, size_t bytes
#define EXT_DECLARE(name) int name(EXT_ARGS);
EXT_DECLARE(func_002A09D8)
EXT_DECLARE(func_002A0B18)
EXT_DECLARE(func_002A0C00)
EXT_DECLARE(func_002A0C10)
EXT_DECLARE(func_002A0C20)
EXT_DECLARE(func_002A0E08)
EXT_DECLARE(func_002A0E18)
EXT_DECLARE(func_002A11E8)
EXT_DECLARE(func_002A1278)
EXT_DECLARE(func_002A1310)
#undef EXT_DECLARE

int func_002A09D8(EXT_ARGS) { return parse_id(state, data, bytes, 1, parse_sequence); }
int func_002A11E8(EXT_ARGS) { return parse_id(state, data, bytes, 2, parse_display); }
int func_002A0B18(EXT_ARGS) { return parse_id(state, data, bytes, 3, parse_quant_matrices); }
int func_002A1278(EXT_ARGS) { return parse_id(state, data, bytes, 4, parse_copyright); }
int func_002A1310(EXT_ARGS) { return parse_id(state, data, bytes, 7, parse_picture_display); }
int func_002A0C20(EXT_ARGS) { return parse_id(state, data, bytes, 8, parse_picture_coding); }

static int unsupported(MpegCompatState *s, const char *message)
{
    if (s) s->rejected = 1;
    MpegCompat_ReportError(message);
    return -2;
}
int func_002A0C00(EXT_ARGS)
{
    (void)data; (void)bytes;
    return unsupported(state, "_sequenceScalableExtension() is not implemented");
}
int func_002A0C10(EXT_ARGS)
{
    (void)data; (void)bytes;
    return unsupported(state, "Unknown Extension");
}
int func_002A0E08(EXT_ARGS)
{
    (void)data; (void)bytes;
    return unsupported(state, "_pictureSpatialScalableExtension is not supported");
}
int func_002A0E18(EXT_ARGS)
{
    (void)data; (void)bytes;
    return unsupported(state, "_pictureTemporalScalableExtension is not supported");
}
#undef EXT_ARGS

int MpegCompat_ParseExtension(MpegCompatState *s, const uint8_t *data, size_t bytes)
{
    if (!s || !data || bytes == 0) {
        MpegCompat_ReportError("missing MPEG extension payload");
        return -1;
    }
    switch (data[0] >> 4) {
    case 1: return func_002A09D8(s, data, bytes);
    case 2: return func_002A11E8(s, data, bytes);
    case 3: return func_002A0B18(s, data, bytes);
    case 4: return func_002A1278(s, data, bytes);
    case 5: return func_002A0C00(s, data, bytes);
    case 7: return func_002A1310(s, data, bytes);
    case 8: return func_002A0C20(s, data, bytes);
    case 9: return func_002A0E08(s, data, bytes);
    case 10: return func_002A0E18(s, data, bytes);
    default: return func_002A0C10(s, data, bytes);
    }
}

int MpegCompat_GetSequence(const MpegCompatState *s, int *width_ext,
                           int *height_ext, int *progressive, int *chroma)
{
    if (!s || !s->sequence_seen) return 0;
    if (width_ext) *width_ext = (int)s->width_extension;
    if (height_ext) *height_ext = (int)s->height_extension;
    if (progressive) *progressive = (int)s->progressive_sequence;
    if (chroma) *chroma = (int)s->chroma_format;
    return 1;
}

int MpegCompat_GetDisplay(const MpegCompatState *s, int *matrix_coefficient)
{
    if (!s || !s->display_seen) return 0;
    if (matrix_coefficient)
        *matrix_coefficient = s->color_description ? (int)s->matrix_coefficients : -1;
    return 1;
}

int MpegCompat_GetPictureCoding(const MpegCompatState *s, int *dc_precision,
                                int *picture_structure, int *frame_pred,
                                int *q_scale, int *intra_vlc, int *alt_scan)
{
    if (!s || !s->picture_seen) return 0;
    if (dc_precision) *dc_precision = (int)s->dc_precision;
    if (picture_structure) *picture_structure = (int)s->picture_structure;
    if (frame_pred) *frame_pred = (int)s->frame_pred_frame_dct;
    if (q_scale) *q_scale = (int)s->q_scale_type;
    if (intra_vlc) *intra_vlc = (int)s->intra_vlc_format;
    if (alt_scan) *alt_scan = (int)s->alternate_scan;
    return 1;
}

const uint8_t *MpegCompat_GetMatrix(const MpegCompatState *s, unsigned which)
{
    if (!s || which >= 4 || !(s->matrix_mask & (1u << which))) return NULL;
    return s->matrix[which];
}
