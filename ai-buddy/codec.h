// IMA blocks match the existing PassportBridge compact format. The first
// sample is literal. Subsequent 4-bit codes start at the low nibble.
static const int16_t steps[] = {
    7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,
    66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,
    371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,
    1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,
    5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,
    18500,20350,22385,24623,27086,29794,32767
};
static void advance(int *value, int *index, unsigned code) {
    static const int8_t delta[] = {-1,-1,-1,-1,2,4,6,8};
    int step = steps[*index], change = step >> 3;
    if (code & 4) change += step;
    if (code & 2) change += step >> 1;
    if (code & 1) change += step >> 2;
    *value += code & 8 ? -change : change;
    if (*value > 32767) *value = 32767;
    if (*value < -32768) *value = -32768;
    *index += delta[code & 7];
    if (*index < 0) *index = 0;
    if (*index > 88) *index = 88;
}

static void encode(const int16_t *pcm, unsigned samples, uint8_t *out) {
    int value = pcm[0], index = 0;
    out[0] = value; out[1] = (uint16_t)value >> 8; out[2] = out[3] = 0;
    for (unsigned i = 1; i < samples; i++) {
        int diff = pcm[i] - value, step = steps[index];
        unsigned code = 0;
        if (diff < 0) { code = 8; diff = -diff; }
        if (diff >= step) { code |= 4; diff -= step; }
        if (diff >= (step >> 1)) { code |= 2; diff -= step >> 1; }
        if (diff >= (step >> 2)) code |= 1;
        advance(&value, &index, code);
        unsigned at = 4 + (i - 1) / 2;
        if (i & 1) out[at] = code;
        else out[at] |= code << 4;
    }
}

static void decode(const uint8_t *block, int16_t *out) {
    int value = (int16_t)(block[0] | block[1] << 8);
    int index = block[2] > 88 ? 88 : block[2];
    out[0] = value;
    for (unsigned i = 1; i < 800; i++) {
        unsigned pair = block[4 + (i-1)/2];
        advance(&value, &index, i & 1 ? pair & 15 : pair >> 4);
        out[i] = value;
    }
}
