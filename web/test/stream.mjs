// Exercise the real stream handlers with deterministic browser API stand-ins.
import { readFileSync } from 'node:fs';
import assert from 'node:assert/strict';
import vm from 'node:vm';

const source = readFileSync(new URL('../remotephone.js', import.meta.url), 'utf8');
const classes = ['PhoneConnection', 'VideoPipeline', 'MsePipeline'];
const document = { hidden: true };
const env = vm.createContext({
  document, FRAME_VIDEO_CONFIG: 0, FRAME_VIDEO_KEY: 1,
  EncodedVideoChunk: class { constructor(data) { Object.assign(this, data); } },
  concatBytes: (a, b) => new Uint8Array([...a, ...b]),
});
const code = classes.map(name => source.match(new RegExp('^class ' + name + ' .*?^}', 'ms'))[0]);
const { PhoneConnection, VideoPipeline, MsePipeline } =
  vm.runInContext(code.join('\n') + '\n;({ ' + classes.join(',') + ' })', env);

const conn = Object.create(PhoneConnection.prototype);
const sent = [];
conn.sendCommand = cmd => sent.push([cmd.type, cmd.enabled]);
conn.info = { videoPause: true };
conn.syncVideo();
conn.granted = true;
conn.info = {};
conn.syncVideo();
assert.equal(sent.length, 0);
conn.info.videoPause = true;
conn.syncVideo();
document.hidden = false;
conn.syncVideo();
assert.deepEqual(sent, [['toggle_video', false], ['toggle_video', true]]);

const video = new VideoPipeline({ getContext() {} });
video.config = new Uint8Array([0]);
video.needKey = false;
const decoded = [];
video.decoder = { decodeQueueSize: 8, decode(chunk) { decoded.push(chunk.type); } };
video.feed(2, [1]);
video.decoder.decodeQueueSize = 0;
video.feed(2, [2]);
assert.equal(video.needKey, true);
video.feed(1, [3]);
video.feed(2, [4]);
assert.deepEqual(decoded, ['key', 'delta']);

const mse = Object.create(MsePipeline.prototype);
let frames = 1, paints = 0;
mse.canvas = { width: 50, height: 100 };
mse.ctx = { drawImage() { paints++; } };
mse.video = {
  readyState: 3, videoWidth: 50, videoHeight: 100, currentTime: 1,
  buffered: { length: 1, start: () => 0, end: () => 1 },
  getVideoPlaybackQuality: () => ({ totalVideoFrames: frames }),
};
mse.paint();
mse.paint();
frames++;
mse.paint();
assert.equal(paints, 2);
console.log('stream: ok');
