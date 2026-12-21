#include "product_input.h"
#include "codec.h"
#include "screen.h"

enum { HELLO=1, START, MIC, END, CANCEL, MIC_COMPACT=8, LINE=16, PLAY, SPEECH, FINISH };
enum { HOME, PAGES, LISTEN, WAITING, REPLY, NOTICE, SETTINGS };
#define UUID(n) {0x8d,0x58,0x8c,0x3e,0x42,0x21,0x17,0x83,0xd3,0x4b,0xa6,0x3f,n,0xb1,0x66,0xd4}
#define TRACE(s) ((void)x622_log("Buddy: " s, sizeof("Buddy: " s)-1))
static const x622_ble_config_t profile = {
    .version=X622_BLE_CONFIG_VERSION, .size=sizeof(x622_ble_config_t),
    .role=X622_BLE_ROLE_STREAM, .flags=1, .name="TGMe#",
    .service_uuid=UUID(0), .rx_uuid=UUID(1), .tx_uuid=UUID(2)
};
static product_input_t keys;
static unsigned ready, exiting, opened, online, greeted, dirty, mode, goal, page, pageCount;
static unsigned expanded, previousMode, logging, saveFailed;
static uint64_t saveAt;
static char levels[18];
static void savePreferences(void);
static unsigned confirmed, receivedGoals, pickedGoal;
static uint64_t nextHello, reopenAt;
static unsigned retries, sentHello, rendered;
static unsigned recording, releasing, playback, finishing, audioMode, frames, lastSeq, epoch;
static int passkey, failed, linkState;
static uint64_t nextCheck, lastSound, startedAt, now, lastTx;
static char goals[3][100], progress[4], pages[32][205], answer[205];
static const char *notice;
static uint8_t tx[410], in[408], buf[768];
static unsigned txLen, inLen, offset, available;
// One encoded FIFO decouples the four-frame native capture queue from BLE.
// A negotiated 8 kHz frame takes 210 bytes on the wire instead of 410.
static unsigned hostCompact, compactMic, sent;
static uint8_t micFIFO[8192];
static struct { x622_audio_frame_header_t header; int16_t pcm[800]; } capture;

static void show(unsigned target) {
    if (target!=HOME && target!=PAGES && target!=SETTINGS) expanded=0;
    mode=target; dirty=1;
}
static void message(const char *s) { notice=s; show(NOTICE); }
static void stopAudio(void) {
    if (playback) dirty=1;
    if (audioMode) (void)x622_pcm_stop();
    audioMode=recording=releasing=playback=finishing=0;
}
static void clearLink(void) {
    stopAudio();
    hostCompact=online=greeted=confirmed=inLen=offset=available=txLen=goal=page=pageCount=0;
    sentHello=rendered=0;
    receivedGoals=pickedGoal=expanded=logging=0;
    for (unsigned i=0;i<3;i++) goals[i][0]=0;
    progress[0]=answer[0]=0;
    passkey=-1; linkState=0;
    show(HOME);
}
static void disconnect(void) {
    clearLink();
    if (opened) (void)x622_ble_stop();
    opened=0;
}
static void leave(void) {
    if (exiting) return;
    savePreferences();
    exiting=1; ready=0;
    disconnect();
    (void)x622_exit();
}
static void fault(void) {
    disconnect();
    if (retries<3) {
        retries++;
        reopenAt=now+1000*retries;
        TRACE("retry");
    } else failed=1;
    dirty=1;
}
static void startBLE(void) {
    disconnect();
    failed=0; reopenAt=0;
    int result=x622_ble_open(&profile,sizeof(profile));
    if (result<0) { failed=result; return; }
    opened=1; nextCheck=now;
}
static void header(unsigned type, unsigned n) {
    tx[0]=0xa7; tx[1]=type; tx[2]=n; tx[3]=n>>8;
    txLen=n+4; lastTx=now;
}
static void sendPending(void) {
    if (!txLen) return;
    int n=x622_ble_send(tx,txLen);
    if (n==X622_ERR_QUEUE_FULL || n==X622_ERR_BUSY || (tx[1]==HELLO && n==X622_ERR_INVALID_STATE)) {
        if (now-lastTx>2000) fault();
        return;
    }
    if (n<0) { fault(); return; }
    if (tx[1]==HELLO) {
        TRACE("hello");
        greeted=1; sentHello++; nextHello=now+1500; dirty=1;
    }
    txLen=0;
}
static void checkBLE(void) {
    x622_ble_status_t status={.passkey=-1};
    if (x622_ble_status(&status,sizeof(status))<0 || status.state<=0) { fault(); return; }
    nextCheck=now+(status.state==3 ? 120 : 40);
    if (online && (status.state!=3 || status.epoch!=epoch)) clearLink();
    // Subscription and pairing can overlap. Keep a passkey visible through
    // state 2/4 changes, but never carry one across links or report its value.
    int code=-1;
    if (status.state==2 || status.state==4) {
        if (status.passkey>=0 && status.passkey<=999999) code=status.passkey;
        else if (status.epoch==epoch) code=passkey;
    }
    if (code!=passkey || linkState!=status.state) {
        passkey=code; linkState=status.state; dirty=1;
        char log[]="Buddy: state=? display=N";
        log[13]='0'+linkState;
        if (code>=0) log[23]='Y';
        (void)x622_log(log,sizeof(log)-1);
    }
    epoch=status.epoch;
    if (status.state==3 && !online) {
        // On bonded reconnects the controller may restore CCCD before the
        // host app has a notification handler. Wait, then retry until ACK.
        online=1; nextHello=now+600;
    }
}

static void begin(unsigned key) {
    if (!greeted || txLen || mode==WAITING || recording) return;
    stopAudio();
    logging=key==PRODUCT_DOWN;
    for (int i=0;i<17;i++) levels[i]=1;
    x622_audio_stream_config_t config={X622_STREAM_CAPTURE,16000,800,0};
    if (x622_pcm_capture_start(&config,sizeof(config))<0) { message("麦克风不可用，请重试"); return; }
    audioMode=X622_STREAM_CAPTURE;
    compactMic=hostCompact;
    recording=key; frames=sent=lastSeq=0; startedAt=lastSound=now;
    tx[4]=key==PRODUCT_DOWN; header(START,1); show(LISTEN);
}
static void abortVoice(const char *reason) {
    stopAudio();
    // A queued START may have been rejected as busy. CANCEL also works at idle.
    header(CANCEL,0); message(reason);
}
static void recordTick(void) {
    if (now-startedAt>60000 || (!releasing && now-lastSound>1400)) {
        TRACE("capture timeout");
        abortVoice("录音中断，请重试"); return;
    }
    if (!(keys.held & recording) && !releasing) {
        releasing=1; dirty=1;
        (void)x622_pcm_stop();
        audioMode=0;
    }
    unsigned bytes=compactMic?204:404, slots=sizeof(micFIFO)/bytes;
    // Continue consuming hardware samples even if the previous BLE write is busy.
    if (!releasing) {
        int result=x622_pcm_read(&capture,sizeof(capture));
        if (result<0 || (result>0 && (result!=sizeof(capture) || capture.header.sample_count!=800 ||
            capture.header.sequence!=lastSeq+1))) {
            TRACE("capture dropped");
            abortVoice("声音不完整，请重试"); return;
        }
        if (result>0) {
            if (frames-sent>=slots) {
                TRACE("capture queue full");
                abortVoice("蓝牙拥堵，请重试"); return;
            }
            lastSeq=capture.header.sequence; lastSound=now;
            int peak=0;
            for (int i=0;i<800;i+=8) {
                int a=capture.pcm[i];
                if (a<0) a=-a;
                if (peak<a) peak=a;
            }
            for (int i=0;i<16;i++) levels[i]=levels[i+1];
            levels[16]=peak>5000?4:peak>1200?3:peak>200?2:1;
            if (frames%4==0) dirty=1;
            // Capture is always 16 kHz. Low-pass each pair before decimation.
            if (compactMic) {
                for (unsigned i=0;i<400;i++)
                    capture.pcm[i]=(capture.pcm[2*i]+capture.pcm[2*i+1])/2;
            }
            encode(capture.pcm,compactMic?400:800,micFIFO+(frames%slots)*bytes);
            frames++;
        }
    }
    if (txLen) return;
    if (sent<frames) {
        const uint8_t *src=micFIFO+(sent%slots)*bytes;
        tx[4]=sent; tx[5]=sent>>8;
        for (unsigned i=0;i<bytes;i++) tx[i+6]=src[i];
        header(compactMic?MIC_COMPACT:MIC,bytes+2);
        sent++;
        return;
    }
    if (!releasing) return;
    if (frames<10) { abortVoice("说话太短，请再试一次"); return; }
    stopAudio();
    tx[4]=frames; tx[5]=frames>>8; header(END,2);
    answer[0]=0; startedAt=now; show(WAITING);
}
static void speakerTick(void) {
    if (!playback) return;
    x622_audio_stream_status_t state;
    if (x622_pcm_status(&state,sizeof(state))<0 || state.state==3 || now-lastSound>2000) {
        stopAudio();
    } else if (finishing && !state.queued && now-lastSound>180) {
        stopAudio();
    }
}
static void copy(char *dest, unsigned capacity, const uint8_t *src, unsigned n) {
    if (n>=capacity) n=capacity-1;
    for (unsigned i=0;i<n;i++) dest[i]=src[i];
    dest[n]=0;
}
static unsigned firstGoal(void) {
    for (unsigned i=0;i<3;i++) if (goals[i][0]) return i;
    return 0;
}
static void update(const uint8_t *s, unsigned n) {
    if (n<2 || s[1]!=':') return;
    unsigned k=s[0]; s+=2; n-=2;
    if (k=='U' && n==1 && s[0]=='8') hostCompact=1;
    else if (k=='P') copy(progress,sizeof(progress),s,n);
    else if (k=='W' || k=='M' || k=='Y') {
        unsigned i=k=='W'?0:k=='M'?1:2;
        copy(goals[i],sizeof(goals[i]),s,n);
        receivedGoals|=1u<<i;
        if (!pickedGoal) goal=firstGoal();
    }
    else if (k=='I' || k=='i') {
        if (k=='I') page=pageCount=0;
        if (n && pageCount<32) copy(pages[pageCount++],205,s,n);
    } else if (k=='A') copy(answer,sizeof(answer),s,n);
    else if (k=='S' && n && !recording) {
        if (*s=='A') show(REPLY);
        else if (*s=='E') { message(answer[0]?answer:"未收到回复，请重试"); }
    } else if (k=='R' && n && !recording) {
        message(*s=='1'?"日志已保存":"保存失败，请重试");
    }
    dirty=1;
}
// A false result retains the entire complete frame until the PCM queue drains.
static int dispatch(unsigned type, const uint8_t *s, unsigned n) {
    if (type==LINE) {
        if (!confirmed) {
            TRACE("host ready");
            confirmed=1; dirty=1; retries=0;
            if (txLen && tx[1]==HELLO) txLen=0;
        }
        unsigned start=0;
        for (unsigned i=0;i<n;i++) if (s[i]=='\n') { update(s+start,i-start); start=i+1; }
    } else if (type==PLAY && !recording && mode==REPLY) {
        stopAudio();
        x622_audio_stream_config_t config={X622_STREAM_PLAYBACK,8000,800,volume};
        if (x622_pcm_playback_start(&config,sizeof(config))>=0) {
            audioMode=X622_STREAM_PLAYBACK; playback=dirty=1; lastSound=now;
        }
    } else if (type==SPEECH && playback && n==404) {
        decode(s,capture.pcm);
        int result=x622_pcm_write(capture.pcm,sizeof(capture.pcm));
        if (result==X622_ERR_QUEUE_FULL || result==X622_ERR_BUSY) return 0;
        if (result<0) {
            stopAudio();
        } else { lastSound=now; }
    } else if (type==FINISH && playback) finishing=1;
    return 1;
}

static void receive(void) {
    for (int budget=0;budget<5;budget++) {
        if (inLen>=4) {
            unsigned n=in[2]+256u*in[3];
            if (in[0]!=0xa7 || n>sizeof(in)-4) { fault(); return; }
            if (inLen==4+n) {
                if (!dispatch(in[1],in+4,n) || exiting) return;
                inLen=0;
            }
        }
        if (offset==available) {
            int bytes=x622_ble_read(buf,sizeof(buf));
            if (bytes<0 || bytes>(int)sizeof(buf)) { fault(); return; }
            if (!bytes) return;
            offset=0; available=bytes;
        }
        unsigned limit=inLen<4?4:4+in[2]+256u*in[3];
        while (offset<available && inLen<limit) in[inLen++]=buf[offset++];
    }
}
// Private, versioned preferences contain no mic, transcript or goal data.
static void loadPreferences(void) {
    uint8_t prefs[2];
    theme=0;volume=65;saveAt=saveFailed=0;
    if (x622_storage_read("panel1",6,prefs,2)==2 && prefs[0]<4 && prefs[1]<=100) {
        theme=prefs[0];volume=prefs[1];
    }
}
static void savePreferences(void) {
    if (!saveAt) return;
    uint8_t prefs[]={theme,volume};
    saveAt=0;
    saveFailed=x622_storage_write("panel1",6,prefs,sizeof(prefs))<0;
    dirty=1;
}
static void changeCard(int up) {
    if (expanded) {
        if (mode==HOME) {
            pickedGoal=1;
            goal=(goal+(up?2:1))%3;
        } else if (pageCount) page=(page+(up?pageCount-1:1))%pageCount;
        dirty=1;
    } else if (up) {
        if (mode==HOME) { pickedGoal=1; goal=(goal+1)%3; }
        show(HOME);
    } else {
        if (mode==PAGES && page+1>=pageCount) { page=0; show(HOME); }
        else { page=mode==PAGES?page+1:0; show(PAGES); }
    }
}
static void handleButtons(void) {
    int tap=keys.click&PRODUCT_CONFIRM;
    if (!confirmed) {
        if (tap) { retries=0; startBLE(); }
        return;
    }
    if (recording) {
        if (tap) abortVoice("已取消");
        return;
    }
    if (mode==WAITING) return;
    if (mode==SETTINGS || mode==HOME || mode==PAGES) {
        if (product_take_long(&keys,PRODUCT_CONFIRM,now,600)) {
            if (mode==SETTINGS) { savePreferences(); show(previousMode); }
            else { previousMode=mode; show(SETTINGS); }
            return;
        }
    }
    if (mode==SETTINGS) {
        if (tap) theme=(theme+1)%4;
        else if (product_repeat(&keys,PRODUCT_UP,now)) volume=volume>=90?100:volume+10;
        else if (product_repeat(&keys,PRODUCT_DOWN,now)) volume=volume<=10?0:volume-10;
        else return;
        dirty=1;saveAt=now+650;
        return;
    }
    if (tap) {
        if (mode==HOME || mode==PAGES) {
            expanded=!expanded;dirty=1;
        } else if (playback) {
            stopAudio(); // Keep the transcript visible.
        } else show(HOME);
    } else if (product_take_long(&keys,PRODUCT_UP,now,380)) begin(PRODUCT_UP);
    else if (product_take_long(&keys,PRODUCT_DOWN,now,380)) begin(PRODUCT_DOWN);
    else if (keys.click&(PRODUCT_UP|PRODUCT_DOWN)) {
        stopAudio();
        if (mode==HOME || mode==PAGES) changeCard(keys.click&PRODUCT_UP);
        else show(HOME);
    }
}

static void composeBoard(void) {
    static const char *const titles[]={"本周目标","本月目标","年度目标"};
    static const char *const empty[]={"本周还没有目标","本月还没有目标","今年还没有目标"};
    unsigned notes=mode==PAGES;
    const char *task=goals[goal][0]?goals[goal]:empty[goal];
    const char *entry=pageCount?pages[page]:"等待行动指示";
    if (expanded) {
        panel(1,7,1);
        label(1,HEADING,INK,notes?"行动指示":titles[goal]);
        if (notes && pageCount) counter(1,page+1,pageCount);
        if (!notes) counter(1,goal+1,3);
        bodyAt(notes?entry:task,2,7,LIT);
        if (!notes && !goals[goal][0]) line(4,MUTED,"在 App 里设置目标");
        if (notes && !pageCount) line(4,MUTED,"长按下键记录第一条日志");
        label(8,CENTER,INK,"○ 收起");
        label(9,CENTER,MUTED,notes?(pageCount>1?"↑ 上一条    ↓ 下一条":"长按 ↓ 记录日志"):"↑ 上一周期   ↓ 下一周期");
        return;
    }
    panel(1,4,!notes);
    label(1,UP_CARD,notes?MUTED:INK,titles[goal]);
    bodyAt(task,2,3,goals[goal][0]?INK:MUTED);
    if (!goals[goal][0]) line(3,MUTED,goals[firstGoal()][0]?"按上键切换周期":"在 App 里设置目标");
    if (progress[0]) {
        unsigned percent=0;
        for (int i=0;progress[i]>='0' && progress[i]<='9';i++) percent=percent*10+progress[i]-'0';
        meter(4,"今日",percent>100?100:percent);
    } else line(4,MUTED,"正在同步今日进度");
    panel(5,7,notes);
    label(5,DOWN_CARD,notes?INK:MUTED,"行动指示");
    if (pageCount) counter(5,page+1,pageCount);
    bodyAt(entry,6,7,pageCount?INK:MUTED);
    if (!pageCount) line(7,MUTED,"长按下键记日志");
    label(8,CENTER,INK,notes?"○ 展开指示    长按 ○ 设置":"○ 展开目标    长按 ○ 设置");
    label(9,CENTER,MUTED,"长按 ↑ 总部对话  ↓ 记日志");
}

static void compose(void) {
    for (int i=0;i<ROWS;i++) layout[i]=(Line){.theme=theme};
    label(0,BRAND,INK,"伟大的我");
    layout[0].value=confirmed;
    rightLabel(0,"AI BUDDY");
    if (failed || !confirmed) {
        panel(1,7,1);
        if (failed) {
            label(1,HEADING,INK,"蓝牙暂不可用");
            bodyAt("请退出其他无线应用后，按圆键重试。",3,6,LIT);
        } else if (reopenAt) {
            label(1,HEADING,INK,"正在重新连接");
            line(3,INK,"请保持此页面打开");
        } else if (passkey>=0 && passkey<=999999) {
            char code[]="000000";
            unsigned number=passkey;
            for (int j=5;j>=0;j--) { code[j]='0'+number%10; number/=10; }
            label(1,HEADING,INK,"蓝牙配对码");
            label(4,CODE,INK,code);
            label(6,CENTER,MUTED,"请在手机或电脑上输入");
        } else if (linkState==2 || linkState==4 || linkState==3) {
            label(1,HEADING,INK,linkState==3?"正在同步":"正在配对");
            line(3,INK,linkState==3?"已加密，等待应用确认":"等待系统提供配对码");
            line(5,MUTED,"请保持此页面打开");
        } else {
            label(1,HEADING,INK,"等待连接");
            line(3,INK,"打开「伟大的我」");
            line(4,INK,"进入设置，开启 AI Buddy");
            line(6,MUTED,"首次连接请确认配对");
        }
        label(8,CENTER,INK,"○ 重新连接");
        label(9,CENTER,MUTED,"左键退出");
    } else if (mode==SETTINGS) {
        panel(1,4,1);
        label(1,HEADING,INK,"播报音量");
        rightLabel(1,"↑ 加  ↓ 减");
        meter(3,"音量",volume);
        panel(5,7,0);
        label(5,HEADING,INK,"屏幕主题");
        counter(5,theme+1,4);
        line(6,LIT,themeNames[theme]);
        rightLabel(6,"○ 切换");
        label(8,CENTER,INK,"长按 ○ 返回");
        label(9,CENTER,MUTED,saveFailed?"仅本次有效，未保存":"AI Buddy  v1.1.0");
    } else if ((mode==HOME || mode==PAGES) && receivedGoals!=7 && !pickedGoal) {
        panel(1,7,1);
        label(1,HEADING,INK,"正在同步目标");
        line(3,INK,"已连接「伟大的我」");
        label(9,CENTER,MUTED,"左键退出");
    } else if (mode==LISTEN || mode==WAITING) {
        panel(1,7,1);
        label(1,HEADING,INK,logging?"记录日志":"总部对话");
        if (mode==LISTEN) {
            label(3,CENTER,LIT,releasing?"正在发送":"正在录音");
            layout[5].style=WAVE;
            rightLabel(5,levels);
            char timer[10]="00:00";
            unsigned secs=frames/20;
            timer[3]='0'+secs/10%10;timer[4]='0'+secs%10;
            label(6,CENTER,INK,timer);
            label(8,CENTER,INK,releasing?"○ 取消":"松开发送     ○ 取消");
        } else {
            label(4,CENTER,LIT,logging?"正在保存日志":"等待总部回复");
            label(8,CENTER,INK,"语音已发送");
        }
    } else if (mode==NOTICE || mode==REPLY) {
        panel(1,7,1);
        label(1,HEADING,INK,mode==NOTICE?(logging?"记录日志":"提示"):"总部回复");
        if (playback) rightLabel(1,"播报中");
        bodyAt(mode==NOTICE?notice:answer,2,7,LIT);
        label(8,CENTER,INK,playback?"○ 停止播报":"○ 返回主页");
        label(9,CENTER,MUTED,mode==NOTICE?"长按 ↓ 记日志":"长按 ↑ 继续对话");
    } else composeBoard();
    dirty=0;
}

void xapp_init(void) {
    loadPreferences();
    product_input_reset(&keys);
    exiting=ready=opened=failed=now=nextCheck=0;
    retries=reopenAt=0;
    clearLink();
    for (int i=0;i<ROWS;i++) shown[i].theme=255;
    compose();
    if (background()<0 || paint(ROWS)<0) { leave(); return; }
    ready=1;
}
X622_EXPORT("xapp_startup_ready") int32_t xapp_startup_ready(void) { return ready && !exiting; }

void xapp_tick(uint64_t ms) {
    if (exiting) return;
    now=ms;
    int input=product_input_poll(&keys,now);
    if (input<0 && recording) abortVoice("按键异常，录音已取消");
    if (keys.down & PRODUCT_BACK) { leave(); return; }
    if (!opened && !failed && now>=reopenAt) startBLE();
    if (opened && now>=nextCheck) checkBLE();
    if (online) {
        if (!confirmed && !txLen && now>=nextHello) {
            if (sentHello>=6) { TRACE("host timeout"); fault(); }
            else { tx[4]=1; header(HELLO,1); }
        }
        sendPending();
        if (greeted) {
            speakerTick();
            receive();
            if (exiting) return;
        }
    }
    handleButtons();
    if (saveAt && now>=saveAt && !audioMode) savePreferences();
    if (recording) recordTick();
    if (mode==WAITING && now-startedAt>65000) message("等待超时，请查看 App");
    if (dirty) compose();
    int pending=paint(2);
    if (pending<0) { leave(); return; }
    if (!pending && !rendered && mode==HOME && receivedGoals==7) {
        if (!goals[goal][0]) TRACE("dashboard empty");
        else if (goal==0) TRACE("dashboard week");
        else if (goal==1) TRACE("dashboard month");
        else TRACE("dashboard year");
        rendered=1;
    }
}
void xapp_event(uint32_t a,uint32_t b,uint32_t c,uint32_t d,uint32_t e) {
    (void)a; (void)b; (void)c; (void)d; (void)e;
}
void xapp_shutdown(void) { savePreferences(); disconnect(); ready=0; exiting=1; }
