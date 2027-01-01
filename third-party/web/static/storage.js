// Dung lượng bản ghi và số ngày lưu, nằm trên thẻ Bản ghi.

const keepDialog = $('keepDialog');
const keepForm = $('keepForm');
let keepDays = 0;

let storageAt = 0;             // lần hỏi gần nhất

async function showStorage() {
  storageAt = Date.now();
  let s;
  try {
    s = await api('GET', '/api/storage');
  } catch (e) {
    $('storage').hidden = true;        // camera_manager bản cũ chưa có chức năng này
    return;
  }
  keepDays = s.keep_days;
  // Không thấy ổ nào thì total là 0
  showSummary('sumDisk', 'Ổ ghi', s.total ? `trống ${size(s.free)} / ${size(s.total)}` : 'chưa có ổ nào', !s.total);
  $('sumDisk').hidden = false;
  let text = `Giữ bản ghi ${s.keep_days} ngày. Đang dùng ${size(s.used)}, `;
  text += s.total ? `còn trống ${size(s.free)}.` : 'không thấy ổ nào để ghi.';
  if (s.estimated_days > 0) {
    text += ` Ổ này chứa được khoảng ${Math.round(s.estimated_days)} ngày.`;
    if (s.estimated_days < s.keep_days) text += ' Ổ sẽ đầy trước, khi đó file cũ nhất bị xóa sớm hơn.';
  }
  $('storageInfo').textContent = text;
  $('storage').hidden = false;
}

$('changeKeep').onclick = () => {
  keepForm.keep_days.value = keepDays;
  $('keepError').textContent = '';
  keepDialog.showModal();
};
$('keepCancel').onclick = () => keepDialog.close();

keepForm.onsubmit = async (event) => {
  event.preventDefault();
  const days = Number(keepForm.keep_days.value);
  if (days < keepDays && !confirm(`Bản ghi cũ hơn ${days} ngày của mọi camera sẽ bị xóa trong khoảng 1 phút ` +
                                  'và không lấy lại được.\n\nVẫn đổi?')) return;
  const button = keepForm.querySelector('.primary');
  button.disabled = true;
  $('keepError').textContent = '';
  try {
    await api('POST', '/api/storage', new URLSearchParams({ keep_days: days }));
    keepDialog.close();
    showStorage();
  } catch (e) {
    $('keepError').textContent = e.message;
  }
  button.disabled = false;
};

// ---------- Ổ rời ----------
async function showDisks() {
  let list;
  try {
    list = await api('GET', '/api/disks');
  } catch (e) {
    $('disks').hidden = true;          // camera_manager bản cũ chưa có chức năng này
    return;
  }
  const used = list.filter((d) => d.used).length;
  $('diskInfo').textContent = used ? `Đang ghi vào ${used} ổ rời, mỗi file mới chọn ổ còn trống nhiều nhất.`
    : 'Chưa có ổ rời nào để ghi nên camera KHÔNG ĐƯỢC GHI. Hãy cắm ổ rồi bấm "Dùng để ghi".';
  $('diskInfo').classList.toggle('error', !used);
  $('diskList').replaceChildren(...list.map((d) => {
    const item = element('li', d.used ? 'used' : '');
    const full = element('progress');
    full.max = d.total || 1;
    full.value = d.total - d.free;
    const button = element('button', d.used ? 'danger' : '', d.used ? 'Thôi dùng' : 'Dùng để ghi');
    button.type = 'button';
    button.onclick = () => changeDisk(d, used, button);
    item.append(element('strong', '', d.path), full,
      element('span', 'muted', `trống ${size(d.free)} / ${size(d.total)}`), button);
    return item;
  }));
  $('disks').hidden = false;
}

async function changeDisk(disk, used, button) {
  const question = disk.used
    ? `Thôi ghi vào ${disk.path}? Bản ghi trên ổ vẫn còn, nhưng web không tìm thấy chúng nữa.` +
      (used === 1 ? ' Đây là ổ cuối cùng, nên MỌI CAMERA SẼ NGỪNG GHI.' : '') +
      '\n\nHãy chờ 5 phút cho các file đang ghi đóng lại rồi mới rút ổ.'
    : `Dùng ${disk.path} để ghi hình? Dữ liệu có sẵn trên ổ không bị xóa.`;
  if (!confirm(question)) return;
  button.disabled = true;
  try {
    await api('POST', `/api/disks/${disk.used ? 'remove' : 'add'}`, new URLSearchParams({ path: disk.path }));
  } catch (e) {
    alert(e.message);
  }
  showStorage();
  showDisks();
}
$('findDisks').onclick = showDisks;

let storageShown = false;
onCameras.push((tab) => {
  const open = tab === 'recordings';
  if (open && !storageShown) {
    showStorage();
    showDisks();                 // chỉ hỏi lúc vừa mở thẻ
  } else if (Date.now() - storageAt > 60000) showStorage();      // thanh cuối trang cần số mới, mỗi phút là đủ
  storageShown = open;
});
