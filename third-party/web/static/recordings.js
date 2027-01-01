// Thẻ Bản ghi: tìm theo camera và thời gian, tải file về.

const filter = $('filter');
const MAX_ROWS = 500;

// Giờ địa phương dạng 2027-01-01T12:00, đúng dạng API cần
function localTime(date) {
  const two = (n) => String(n).padStart(2, '0');
  return `${date.getFullYear()}-${two(date.getMonth() + 1)}-${two(date.getDate())}` +
         `T${two(date.getHours())}:${two(date.getMinutes())}`;
}

function size(bytes) {
  return bytes >= 1e9 ? `${(bytes / 1e9).toFixed(2)} GB` : `${(bytes / 1e6).toFixed(1)} MB`;
}

async function search() {
  const query = new URLSearchParams(new FormData(filter));
  if (!query.get('camera')) query.delete('camera');
  $('found').textContent = 'Đang tìm...';
  $('rows').replaceChildren();
  let list;
  try {
    list = await api('GET', `/api/recordings?${query}`);
  } catch (e) {
    $('found').textContent = e.message;
    return;
  }
  list.sort((a, b) => (a.start < b.start ? 1 : -1));       // mới nhất trước
  const total = list.reduce((sum, r) => sum + r.size, 0);
  $('found').textContent = list.length
    ? `${list.length} file, ${size(total)}` + (list.length > MAX_ROWS ? `. Chỉ hiện ${MAX_ROWS} file mới nhất` : '')
    : 'Không có bản ghi nào trong khoảng này';
  $('rows').replaceChildren(...list.slice(0, MAX_ROWS).map((r) => {
    const row = element('tr');
    const link = element('a', '', 'Tải về');
    link.href = `/api/recordings/${encodeURIComponent(r.camera)}/${encodeURIComponent(r.file)}`;
    link.download = '';
    const last = element('td');
    if (r.recording) last.append(element('span', 'muted', 'Đang ghi'));
    else last.append(link);
    row.append(element('td', '', r.camera), element('td', '', r.start.replace('T', ' ')),
      element('td', '', r.end.replace('T', ' ')), element('td', '', size(r.size)), last);
    return row;
  }));
}

filter.onsubmit = (event) => { event.preventDefault(); search(); };

// ---------- Bật, tắt ghi ----------
// Áp dụng cho camera đang chọn trong ô lọc, hoặc cho tất cả
let recordBusy = false;

function chosenCameras() {
  return cameras.filter((c) => c.recording !== undefined && (!filter.camera.value || c.name === filter.camera.value));
}

function showRecordControl() {
  const list = chosenCameras();
  $('recordControl').hidden = !list.length;      // camera_manager bản cũ chưa có chức năng này
  if (!list.length || recordBusy) return;
  const target = filter.camera.value || 'tất cả';
  const on = list.filter((c) => c.recording).length;
  // Bản cũ không có writing, khi đó chỉ biết camera có đang chạy hay không
  const writing = list.filter((c) => c.recording && c.state === 'Online' && c.writing !== false).length;
  const broken = list.filter(storageBroken).length;
  $('recordInfo').textContent = `Đang ghi ${writing}/${list.length} camera.` +
    (broken ? ` ${broken} camera không ghi được vì ổ ghi lỗi.` : '');
  $('recordInfo').classList.toggle('error', broken > 0);
  $('recordStop').textContent = `Dừng ghi ${target}`;
  $('recordStart').textContent = `Ghi lại ${target}`;
  $('recordStop').hidden = on === 0;
  $('recordStart').hidden = on === list.length;
}

async function setRecording(on) {
  const list = chosenCameras().filter((c) => c.recording !== on).map((c) => c.name);
  if (!on && !confirm(`Dừng ghi ${list.join(', ')}? Vẫn xem trực tiếp được, nhưng sẽ không có bản ghi cho tới khi bấm "Ghi lại".`)) return;
  recordBusy = $('recordStop').disabled = $('recordStart').disabled = true;
  $('recordInfo').textContent = on ? 'Đang bật ghi...' : 'Đang dừng ghi, chờ đóng file...';
  const errors = [];
  await Promise.all(list.map((name) =>
    api('POST', `/api/cameras/${encodeURIComponent(name)}/recording/${on ? 'start' : 'stop'}`)
      .catch((e) => errors.push(`${name}: ${e.message}`))));
  recordBusy = $('recordStop').disabled = $('recordStart').disabled = false;
  if (!$('login').hidden) return;                // vừa hết phiên đăng nhập
  if (errors.length) alert(errors.join('\n'));
  await refresh();
  search();
}
$('recordStop').onclick = () => setRecording(false);
$('recordStart').onclick = () => setRecording(true);
filter.camera.onchange = showRecordControl;

let opened = false;
onCameras.push((tab) => {
  if (tab !== 'recordings') { opened = false; return; }
  const select = filter.camera;
  const names = cameras.map((c) => c.name);
  if (names.join() !== [...select.options].slice(1).map((o) => o.value).join()) {
    const chosen = select.value;
    select.replaceChildren(new Option('Tất cả', ''), ...names.map((n) => new Option(n, n)));
    select.value = names.includes(chosen) ? chosen : '';
  }
  showRecordControl();
  if (opened) return;                // chỉ tự tìm lúc vừa mở thẻ
  opened = true;
  const now = new Date();
  filter.from.value = localTime(new Date(now - 3600 * 1000));
  filter.to.value = localTime(new Date(now.getTime() + 60 * 1000));
  search();
});
