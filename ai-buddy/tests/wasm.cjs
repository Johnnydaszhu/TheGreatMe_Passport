// Execute the final packaged module with the real resources and simulated X622 imports.
const fs=require('fs'), assert=require('assert');
const data=fs.readFileSync(process.argv[2]), out=process.argv[3];
const start=data.indexOf(Buffer.from([0,97,115,109,1,0,0,0]),256);
assert.strictEqual(start,256);
const wasm=data.subarray(start,start+data.readUInt32LE(28));
const glyph=fs.readFileSync('resources/text.b1');
assert(data.includes(glyph));
const screen=Buffer.alloc(240*240*3);
function pixel(x,y,c) {
  const at=(y*240+x)*3;
  screen[at]=c>>11<<3;screen[at+1]=c>>5<<2;screen[at+2]=c<<3;
}
function save(name){fs.writeFileSync(out+'/'+name+'.ppm',Buffer.concat([Buffer.from('P6\n240 240\n255\n'),screen]));}
let starts=0, captureAt=0, seq=0, sent=[];
let state=1, input=0, time=0, launched=false, received=Buffer.alloc(0);
const mem=()=>Buffer.from(instance.exports.memory.buffer);
const api={
 log:()=>0,storage_read:()=>-1,storage_write:()=>0,
 input_state:()=>input,exit:()=>{launched=false;return 0;},
 ble_open:(addr,n)=>{assert.strictEqual(n,236);assert.strictEqual(mem().subarray(addr+48,addr+64).toString('hex'),'8d588c3e42211783d34ba63f00b166d4');return 0;},
 ble_status:(addr,n)=>{let b=mem();b.fill(0,addr,addr+n);b.writeInt32LE(state,addr);b.writeInt32LE(3018,addr+8);return n;},
 ble_read:(addr,n)=>{let size=Math.min(n,received.length,17);received.copy(mem(),addr,0,size);received=received.subarray(size);return size;},
 ble_send:(p,n)=>{assert.strictEqual(mem()[p],167);sent.push(Buffer.from(mem().subarray(p,p+n)));return 0;},ble_stop:()=>0,
 pcm_capture_start:()=>{starts++;captureAt=time;seq=0;return 0;},
 pcm_stop:()=>{captureAt=0;return 0;},
 pcm_read:(addr,n)=>{
   if(!captureAt || time-captureAt<50*(seq+1))return 0;
   const b=mem(); b.fill(0,addr,addr+n);b.writeUInt32LE(++seq,addr);b.writeUInt32LE(800,addr+12);
   for (let i=0;i<800;i++)b.writeInt16LE([40,600,2500,9000,3000,700,30][seq%7],addr+16+i*2);
   return n;
 },pcm_write:()=>0,pcm_status:(p,n)=>{mem().fill(0,p,p+n);mem().writeUInt32LE(2,p);return n;},pcm_playback_start:()=>0,
 resource_read:(p,l,off,d,n)=>glyph.copy(mem(),d,off,off+n),
 gfx_blit:(x,y,w,h,p,n)=>{const b=mem();for(let i=0;i<w*h;i++)pixel(x+i%w,y+Math.floor(i/w),b.readUInt16LE(p+2*i));return 0;},
 gfx_submit:(p,n)=>{const b=mem();for(let k=p;k<p+n;k+=44){const x=b.readInt16LE(k+4),y=b.readInt16LE(k+6);for(let j=0;j<b.readInt16LE(k+10);j++)for(let i=0;i<b.readInt16LE(k+8);i++)pixel(x+i,y+j,b.readUInt16LE(k+12));}return 0;}
};
const instance=new WebAssembly.Instance(new WebAssembly.Module(wasm),{x622:api});
function tick(n,button=0){input=button;while(n--)instance.exports.xapp_tick(BigInt(time+=20));}
function board(str){const b=Buffer.from(str);received=Buffer.concat([Buffer.from([167,16,b.length,0]),b]);tick(14);}
instance.exports.xapp_init();launched=true;
assert(instance.exports.xapp_startup_ready());tick(4);save('waiting');
state=2;tick(12);save('pair');
const pairing=Buffer.from(screen);state=4;tick(12);assert(screen.equals(pairing));
state=3;tick(120);
board('B:1\nU:8\nP:68\nY:完成第一个作品。\n');save('syncing');
board('M:\nW:\n');save('year');
tick(3,1);tick(5);save('empty-week');
function tap(key){tick(3,key);tick(8);}
function holdOK(){tick(36,8);tick(8);}
tap(8);save('empty-detail');tap(8);
board('W:把第一版做出来，找三位朋友试用。\nI:下午四点前确认试用反馈。\ni:09:30 在地铁上想到了故事的结尾。\n'); save('goals');
tap(8); save('goal-detail'); tap(8);
holdOK();save('settings');tap(8);save('black');tap(8);save('paper');tap(8);save('green');holdOK();save('green-home');
holdOK();tap(8);holdOK();tap(2);tap(2);save('log');tap(8);save('entry');tap(8);tap(1);
board('P:60\nM:完成第一篇短篇小说\nI:今天先写结尾，给主角一个意外的选择。\ni:09:30 在地铁上想到了故事的结尾。\n');tap(1);save('directive');
board('P:100\nM:这条非常长的目标需要完整地展开阅读，最后不能遗漏。\nI:今日工作先专注最重要的一件事，下午完成后再统一处理邮件和消息，今晚整理新的想法。\n');save('long');tap(2);tap(8);save('long-detail');tap(8);tap(1);
board('P:68\nM:把第一版做出来，找三位朋友试用。\nI:下午四点前确认试用反馈。\n');
tick(3,2);tick(5);save('notes');tick(80,1);save('capture');tick(7);save('waiting-hq');
board('A:先约一位朋友试用，记下他第一次停住的地方。\nS:A\n');save('reply');
received=Buffer.from([167,17,0,0]);tick(8);save('playing');tap(8);save('stopped');
assert(fs.readFileSync(out+'/reply.ppm').equals(fs.readFileSync(out+'/stopped.ppm')));
assert(!fs.readFileSync(out+'/reply.ppm').equals(fs.readFileSync(out+'/playing.ppm')));
// A host message alone cannot trigger the microphone, even briefly.
assert.strictEqual(starts,1);
sent=[];
received=Buffer.concat(Array.from({length:236},(_,i)=>Buffer.from([167,i+20,5,0,0,1,2,3,4])));
tick(440);
assert.strictEqual(starts,1);
assert.strictEqual(sent.length,0);
assert(launched);
tap(8);
tick(95,2);tick(12);
assert.strictEqual(starts,2);
assert.strictEqual(sent[0][1],2);
assert.strictEqual(sent[0][4],1);
const frames=sent.slice(1,-1);
assert(frames.length>=10);
assert(frames.every((b,i)=>b[1]===8 && b.length===210 && b.readUInt16LE(4)===i));
assert.strictEqual(sent.at(-1)[1],4);
assert.strictEqual(sent.at(-1).readUInt16LE(4),frames.length);
board('R:1\n');save('saved');
tick(3,4);assert(!launched);instance.exports.xapp_shutdown();
