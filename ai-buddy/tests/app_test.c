#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "main.c"

static unsigned saved;
static uint8_t prefs[2];
int32_t x622_storage_read(const char *k,uint32_t len,void *out,uint32_t n) {
    assert(len==6 && !strcmp(k,"panel1") && n==2);
    if (!saved) return -1;
    memcpy(out,prefs,2);return 2;
}
int32_t x622_storage_write(const char *k,uint32_t len,const void *data,uint32_t n) {
    assert(len==6 && !strcmp(k,"panel1") && n==2);
    memcpy(prefs,data,2);saved++;return 0;
}
static int raw, status, radioBusy, blocked, writes, closes, endSeen, drop, unavailable;
static int presented=-1, session=5;
static unsigned nextPCM;
static unsigned sentFrames;
static uint64_t stamp;
static FILE *font;
int32_t x622_input_state(void) { return raw; }
int32_t x622_log(const char *text,uint32_t n) {
    assert(n>=7 && !strncmp(text,"Buddy: ",7));
    if (!strncmp(text,"Buddy: state=",13)) {
        assert(n==24 && !strncmp(text+14," display=",9) && (text[23]=='N' || text[23]=='Y'));
    } else assert(!strpbrk(text,"0123456789"));
    return 0;
}
int32_t x622_exit(void) { closes++; return 0; }
int32_t x622_ble_open(const x622_ble_config_t *cfg,uint32_t bytes) {
    assert(bytes==236 && cfg->flags==1 && cfg->role==X622_BLE_ROLE_STREAM);
    assert(cfg->tx_uuid[12]==2 && cfg->rx_uuid[12]==1);
    return unavailable?X622_ERR_BUSY:0;
}
int32_t x622_ble_status(x622_ble_status_t *s,uint32_t n) {
    s->state=status; s->passkey=presented; s->epoch=session; return n;
}
int32_t x622_ble_stop(void) { return 0; }
int32_t x622_ble_read(void *data,uint32_t n) { (void)data; (void)n; return 0; }
int32_t x622_ble_send(const void *ptr,uint32_t n) {
    const uint8_t *s=ptr;
    if (radioBusy) return X622_ERR_QUEUE_FULL;
    assert(s[0]==0xa7 && n==4+s[2]+256*s[3]);
    if (s[1]==START) { assert(n==5); sentFrames=0; }
    if (s[1]==MIC || s[1]==MIC_COMPACT) {
        assert(n==(s[1]==MIC?410:210) && s[4]+256u*s[5]==sentFrames); sentFrames++;
    }
    if (s[1]==END) { assert(s[4]==sentFrames && sentFrames>=10); endSeen++; }
    return 0;
}
int32_t x622_pcm_capture_start(const x622_audio_stream_config_t *c,uint32_t n) {
    assert(n==16 && c->sample_rate==16000 && c->volume==0); nextPCM=0;return 0;
}
int32_t x622_pcm_playback_start(const x622_audio_stream_config_t *c,uint32_t n) {
    assert(n==16 && c->sample_rate==8000 && c->frame_samples==800);return 0;
}
int32_t x622_pcm_read(void *data,uint32_t n) {
    if (releasing) return 0;
    x622_audio_frame_header_t *h=data;
    h->sequence=++nextPCM+drop; h->sample_count=800;
    return n;
}
int32_t x622_pcm_status(x622_audio_stream_status_t *s,uint32_t n) { s->queued=0; s->state=2;return n; }
int32_t x622_pcm_write(const void *data,uint32_t n) {
    if (blocked) return -9;
    assert(data && n==1600); writes++; return 0;
}
int32_t x622_pcm_stop(void) { return 0; }
int32_t x622_resource_read(const char *name,uint32_t l,uint32_t at,void *out,uint32_t n) {
    assert(l==7 && !strcmp(name,"text.b1") && !fseek(font,at,SEEK_SET));
    return fread(out,1,n,font);
}
int32_t x622_gfx_submit(const x622_gfx_command_t *s,uint32_t n,int32_t x,int32_t y,int32_t w,int32_t h) {
    assert(n && s && w==240 && h==240);return 0;
}
int32_t x622_gfx_blit(int32_t x,int32_t y,int32_t w,int32_t h,const uint16_t *out,uint32_t n) {
    assert(x>=0 && y>=0 && w+x<=240 && h+y<=240 && n==w*h*2 && out);return 0;
}
static void ticks(int value,int n) {
    raw=value;
    while(n--) { stamp+=20; xapp_tick(stamp); }
}
int main(void) {
    font=fopen("resources/text.b1","rb"); assert(font);
    xapp_init(); assert(xapp_startup_ready());
    unavailable=1; ticks(8,4); assert(failed && !opened && !exiting);
    unavailable=0; status=2; ticks(0,3); ticks(8,2); ticks(0,3); assert(opened && passkey<0);
    presented=1234; ticks(0,5); assert(!strcmp(shown[4].text,"001234"));
    presented=-1; status=4; ticks(0,4); assert(passkey==1234);
    session++; ticks(0,4); assert(passkey<0);
    presented=23; ticks(0,4); assert(passkey==23);
    status=2; presented=-1; ticks(0,4); assert(passkey==23);
    status=1; ticks(0,4); assert(passkey<0);
    status=3; radioBusy=1; ticks(0,9); assert(!greeted && passkey<0);
    ticks(0,28); assert(!greeted && txLen);
    radioBusy=0; ticks(0,5); assert(greeted && mode==HOME && sentHello==1);
    ticks(0,80); assert(sentHello==2 && !confirmed && opened);
    const char *board="B:1\nP:82\nY:年度计划\nM:\nW:\nI:今日记录\ni:第二条\n";
    unsigned len=strlen(board);
    buf[0]=0xa7; buf[1]=LINE; buf[2]=len; buf[3]=0;
    memcpy(buf+4,board,len); available=3; ticks(0,1); assert(!pageCount);
    available=4+len; ticks(0,6);
    assert(pageCount==2 && goal==2 && rendered && !strcmp(shown[2].text,"年度计划"));
    ticks(0,100); assert(sentHello==2 && confirmed && !txLen);
    ticks(1,3); ticks(0,4);
    assert(goal==0 && !strcmp(shown[2].text,"本周还没有目标"));
    update((const uint8_t*)"M:month",7);
    assert(goal==0); // The user's explicit choice survives an unrelated change.
    ticks(8,3); ticks(0,7); assert(expanded && goal==0 && pickedGoal);
    ticks(2,3); ticks(0,6); assert(goal==1 && expanded);
    ticks(8,3); ticks(0,6); assert(goal==1 && !expanded);
    ticks(8,35); ticks(0,6); assert(mode==SETTINGS && !recording && !expanded);
    ticks(8,3); ticks(0,6); assert(theme==1 && !saved);
    ticks(2,3); ticks(0,6); assert(volume==55);
    ticks(8,37); ticks(0,6); assert(mode==HOME && !expanded && saved==1 && !recording);
    loadPreferences(); assert(volume==55 && theme==1);
    prefs[0]=5; loadPreferences(); assert(volume==65 && theme==0);
    pickedGoal=0;
    update((const uint8_t*)"W:week",6); assert(goal==0);
    update((const uint8_t*)"W:",2); assert(goal==1);
    update((const uint8_t*)"M:",2); assert(goal==2);
    update((const uint8_t*)"Y:",2); assert(goal==0 && !goals[0][0]);
    ticks(2,3); ticks(0,3); assert(mode==PAGES && page==0);
    ticks(2,3); ticks(0,3); assert(page==1);
    ticks(8,3); ticks(0,7); assert(mode==PAGES && expanded && page==1);
    ticks(8,34);ticks(0,6);assert(mode==SETTINGS);
    ticks(8,34);ticks(0,6);assert(mode==PAGES && expanded && page==1);
    ticks(1,3); ticks(0,6); assert(page==0 && expanded);
    ticks(8,3); ticks(0,6); assert(mode==PAGES && !expanded && page==0);
    ticks(1,3); ticks(0,6); assert(mode==HOME && !expanded);
    ticks(1,38); ticks(0,5); assert(mode==WAITING && endSeen==1);
    dispatch(LINE,(const uint8_t*)"A:ok\nS:A\n",9); assert(mode==REPLY);
    dispatch(PLAY,0,0); assert(playback);
    blocked=1; uint8_t block[404]={0};
    assert(!dispatch(SPEECH,block,404)); assert(!writes);
    blocked=0; assert(dispatch(SPEECH,block,404)); assert(writes==1);
    dispatch(FINISH,0,0); ticks(0,12); assert(!audioMode);
    dispatch(PLAY,0,0); assert(playback);
    ticks(8,3);ticks(0,7);
    assert(!playback && mode==REPLY && !strcmp(answer,"ok"));
    ticks(8,3);ticks(0,7); assert(mode==HOME && !expanded);
    ticks(1,25);assert(recording==PRODUCT_UP);
    ticks(9,3);ticks(1,4);ticks(0,6);
    assert(!recording && mode==NOTICE && endSeen==1);
    dispatch(LINE,(const uint8_t*)"A:ok\nS:A\n",9);
    // Unrecognized host frames cannot start a recording or close the app.
    const uint8_t unknown[5]={0};
    for (unsigned type=20; type<256; type++) dispatch(type,unknown,sizeof(unknown));
    ticks(0,180); assert(!recording && !audioMode && !exiting && mode==REPLY);
    // A blocked transport longer than the native queue must not drop microphone input.
    dispatch(LINE,(const uint8_t*)"U:8\n",4); assert(hostCompact);
    ticks(1,26); assert(recording && compactMic);
    radioBusy=1; ticks(1,20); assert(recording && frames-sent>=19);
    ticks(0,5); assert(releasing && !audioMode);
    radioBusy=0; ticks(0,35); assert(mode==WAITING && sentFrames==frames);
    dispatch(LINE,(const uint8_t*)"A:ok\nS:A\n",9); endSeen=1;
    drop=1; ticks(2,30); ticks(0,5); assert(endSeen==1 && mode==NOTICE);
    drop=0; ticks(2,38); assert(recording==PRODUCT_DOWN);
    status=1; ticks(0,12); assert(!online && !recording && !pageCount && !receivedGoals && !pickedGoal);
    status=3; ticks(0,490); assert(!opened && reopenAt && !failed);
    ticks(0,90); assert(opened && greeted && sentHello==1 && !confirmed);
    dispatch(LINE,(const uint8_t*)board,len);
    ticks(4,3); assert(exiting);
    xapp_shutdown(); assert(closes==1 && !opened && !ready);
    fclose(font);
    return 0;
}
