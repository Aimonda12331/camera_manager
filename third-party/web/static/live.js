// Thẻ Trực tiếp: mỗi camera một ô, xem bằng WebRTC.

const STATES = {
  Connecting: 'Đang kết nối camera...',
  Offline: 'Camera mất kết nối, đang tự thử lại',
  AuthFailed: 'Camera từ chối đăng nhập, kiểm tra tài khoản và mật khẩu',
  Stopping: 'Đang tắt...',
};
const tiles = new Map();       // tên camera → { root, player, ... }

// Xem một camera. Mất kết nối thì tự mở lại, chờ lâu dần từ 2 tới 15 giây
class Player {
  constructor(name, video, showMessage) {
    this.name = name;
    this.video = video;
    this.showMessage = showMessage;
    this.fails = 0;
    this.closed = false;
    this.open();
  }

  async open() {
    this.showMessage('Đang mở hình...');
    this.playing = false;
    const pc = new RTCPeerConnection();
    this.pc = pc;
    pc.addTransceiver('video', { direction: 'recvonly' });
    pc.ontrack = (e) => { this.video.srcObject = new MediaStream([e.track]); };
    this.video.onplaying = () => { this.fails = 0; this.playing = true; this.showMessage(''); };
    pc.onconnectionstatechange = () => {
      if (pc !== this.pc) return;
      clearTimeout(this.lost);
      if (pc.connectionState === 'failed') this.retry('Mất kết nối, đang mở lại...');
      // "disconnected" có thể tự khỏi, nên chờ 5 giây
      if (pc.connectionState === 'disconnected') {
        this.lost = setTimeout(() => this.retry('Mất kết nối, đang mở lại...'), 5000);
      }
    };
    try {
      await pc.setLocalDescription(await pc.createOffer());
      await gathered(pc);
      if (pc !== this.pc) return;
      const res = await fetch(`/live/${encodeURIComponent(this.name)}`, {
        method: 'POST', headers: { 'Content-Type': 'application/sdp' }, body: pc.localDescription.sdp,
      });
      if (res.status === 401) return showLogin();
      const text = await res.text();
      const session = res.headers.get('Location');
      if (pc !== this.pc) {                       // đã đóng ô trong lúc chờ
        if (res.ok) endSession(session);
        return;
      }
      if (!res.ok) {
        let message = 'Không mở được hình';
        try { message = JSON.parse(text).error || message; } catch (e) { /* không phải JSON */ }
        return this.retry(message, res.status === 415);
      }
      this.session = session;
      await pc.setRemoteDescription({ type: 'answer', sdp: text });
      this.watch = setTimeout(() => {
        // Thẻ trình duyệt đang ẩn thì video chưa phát là bình thường
        if (pc !== this.pc || this.playing || (document.hidden && pc.connectionState === 'connected')) return;
        this.retry(pc.connectionState === 'connected' ? 'Camera chưa gửi hình, đang mở lại...'
          : 'Không nhận được hình, kiểm tra tường lửa cổng 8189');
      }, 15000);
    } catch (e) {
      if (pc === this.pc) this.retry('Mất kết nối tới server web');
    }
  }

  // giveUp: thử lại cũng không được, ví dụ trình duyệt không hỗ trợ H.265
  retry(message, giveUp) {
    this.release();
    this.showMessage(message);
    if (this.closed || giveUp) return;
    this.again = setTimeout(() => this.open(), Math.min(2000 * 2 ** this.fails++, 15000));
  }

  release() {
    clearTimeout(this.lost);
    clearTimeout(this.watch);
    clearTimeout(this.again);
    if (this.pc) this.pc.close();
    this.pc = null;
    this.video.srcObject = null;
    if (this.session) endSession(this.session);
    this.session = null;
  }

  close() {
    this.closed = true;
    this.release();
  }
}

function endSession(url) {
  fetch(url, { method: 'DELETE', keepalive: true }).catch(() => {});
}

// Chờ trình duyệt tìm xong địa chỉ mạng của nó, tối đa 2 giây
function gathered(pc) {
  return new Promise((resolve) => {
    if (pc.iceGatheringState === 'complete') return resolve();
    setTimeout(resolve, 2000);
    pc.addEventListener('icegatheringstatechange', () => {
      if (pc.iceGatheringState === 'complete') resolve();
    });
  });
}

function makeTile(name) {
  const root = element('article', 'tile');
  const screen = element('div', 'screen');
  const video = element('video');
  video.muted = true;                // trình duyệt chỉ cho tự phát khi tắt tiếng
  video.autoplay = true;
  video.playsInline = true;
  const message = element('p', 'message');
  screen.title = 'Bấm đúp để phóng to hoặc thu nhỏ';
  screen.ondblclick = () => toggleZoom(name);
  screen.append(video, message);

  const bar = element('div', 'bar');
  const dot = element('span', 'dot');
  const stats = element('span', 'stats');
  const full = iconButton('full', 'Toàn màn hình');
  full.onclick = () => {
    if (screen.requestFullscreen) screen.requestFullscreen();
    else if (video.webkitEnterFullscreen) video.webkitEnterFullscreen();     // iPhone
  };
  const off = iconButton('power', 'Tắt camera');
  off.onclick = () => {
    if (confirm(`Tắt ${name}? Camera này sẽ ngừng ghi hình.`)) command(name, 'stop');
  };
  const badge = element('span', 'badge');
  const record = iconButton('pause', 'Dừng ghi');
  const actions = element('div', 'bar-actions');
  const tile = { root, video, message, dot, stats, badge, record, recordBusy: false, player: null };
  record.onclick = () => toggleRecording(name, tile);
  const title = element('strong', '', name);
  title.title = name;
  actions.append(record, full, off, removeButton(name));
  bar.append(dot, title, badge, stats, actions);
  root.append(screen, bar);
  return tile;
}

// Dừng ghi hoặc ghi lại, camera vẫn chạy. Lệnh dừng chỉ trả lời khi đã đóng xong file, có thể mất vài giây
async function toggleRecording(name, tile) {
  const camera = cameras.find((c) => c.name === name);
  if (!camera) return;
  const stop = camera.recording;
  if (stop && !confirm(`Dừng ghi ${name}? Vẫn xem trực tiếp được, nhưng sẽ không có bản ghi cho tới khi bấm "Ghi lại".\n\n` +
                       'Hình sẽ đứng vài giây vì camera phải kết nối lại.')) return;
  tile.recordBusy = tile.record.disabled = true;
  tile.badge.className = 'badge off';
  tile.badge.textContent = stop ? 'Đang dừng ghi...' : 'Đang bật ghi...';
  await command(name, stop ? 'recording/stop' : 'recording/start');
  tile.recordBusy = false;
  const now = cameras.find((c) => c.name === name);
  if (now) showRecording(tile, now);
}

// Muốn ghi, đang có hình mà vẫn không ghi được
function storageBroken(c) {
  return c.recording && c.state === 'Online' && c.writing === false;
}

function showRecording(tile, camera) {
  const recording = camera.recording;
  tile.record.hidden = recording === undefined;       // camera_manager bản cũ chưa có chức năng này
  if (tile.recordBusy) return;
  const broken = storageBroken(camera);
  const state = broken ? 'broken' : recording === false ? 'off' : 'rec';
  tile.badge.className = 'badge ' + state;
  tile.badge.textContent = { broken: 'Ổ ghi lỗi', off: 'Không ghi', rec: 'REC' }[state];
  // Mất hình thì không thể đang ghi, nên không hiện REC
  tile.badge.hidden = recording === undefined || (state === 'rec' && camera.state !== 'Online');
  tile.record.disabled = false;
  setIcon(tile.record, recording ? 'pause' : 'record', recording ? 'Dừng ghi' : 'Ghi lại');
}

function closeTile(tile) {
  if (tile.player) tile.player.close();
  tile.player = null;
}

function closeAllPlayers() {
  for (const tile of tiles.values()) closeTile(tile);
  tiles.clear();
  $('tiles').replaceChildren();
}

onCameras.push((tab) => {
  if (tab !== 'live') return closeAllPlayers();      // thẻ đang ẩn thì không tải hình

  const shown = visibleCameras();
  for (const [name, tile] of tiles) {
    if (shown.some((c) => c.name === name)) continue;
    closeTile(tile);
    tile.root.remove();
    tiles.delete(name);
  }
  for (const c of shown) {
    if (!tiles.has(c.name)) {
      tiles.set(c.name, makeTile(c.name));
    }
    const tile = tiles.get(c.name);
    const online = c.state === 'Online';
    tile.dot.classList.toggle('on', online);
    showRecording(tile, c);
    tile.stats.textContent = online ? `${c.fps.toFixed(0)} fps, ${c.mbps.toFixed(1)} Mbps` : '';
    if (online && !tile.player) {
      tile.player = new Player(c.name, tile.video, (text) => { tile.message.textContent = text; });
    } else if (!online) {
      closeTile(tile);
      tile.message.textContent = STATES[c.state] || c.state;
    }
  }

  // Chỉ thêm và bớt ô cần đổi, vì gỡ thẻ video ra rồi gắn lại sẽ làm hình bị dừng
  const box = $('tiles');
  const want = shown.map((c) => tiles.get(c.name).root);
  for (const e of [...box.children]) if (!want.includes(e)) e.remove();
  want.forEach((e, i) => { if (e !== box.children[i]) box.insertBefore(e, box.children[i] || null); });
  box.dataset.count = want.length;
  box.dataset.size = gridSize;
  if (!want.length) box.append(element('p', 'empty', 'Không có camera nào đang chạy'));

  const stopped = cameras.filter((c) => c.state === 'Stopped');
  $('stopped').replaceChildren(...stopped.map((c) => {
    const chip = element('span', 'chip', `${c.name} đang tắt`);
    const on = element('button', '', 'Bật');
    on.onclick = () => { on.disabled = true; command(c.name, 'start'); };
    chip.append(on, removeButton(c.name));
    return chip;
  }));
});

window.addEventListener('pagehide', closeAllPlayers);
window.addEventListener('pageshow', (e) => { if (e.persisted) refresh(); });   // quay lại bằng nút Back
