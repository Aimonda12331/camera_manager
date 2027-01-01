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
  if (opened) return;                // chỉ tự tìm lúc vừa mở thẻ
  opened = true;
  const now = new Date();
  filter.from.value = localTime(new Date(now - 3600 * 1000));
  filter.to.value = localTime(new Date(now.getTime() + 60 * 1000));
  search();
});
