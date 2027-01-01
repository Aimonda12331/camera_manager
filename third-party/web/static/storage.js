// Dung lượng bản ghi và số ngày lưu, nằm trên thẻ Bản ghi.

const keepDialog = $('keepDialog');
const keepForm = $('keepForm');
let keepDays = 0;

async function showStorage() {
  let s;
  try {
    s = await api('GET', '/api/storage');
  } catch (e) {
    $('storage').hidden = true;        // camera_manager bản cũ chưa có chức năng này
    return;
  }
  keepDays = s.keep_days;
  let text = `Giữ bản ghi ${s.keep_days} ngày. Đang dùng ${size(s.used)}, ổ còn trống ${size(s.free)}.`;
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

let storageShown = false;
onCameras.push((tab) => {
  const open = tab === 'recordings';
  if (open && !storageShown) showStorage();       // chỉ hỏi lúc vừa mở thẻ
  storageShown = open;
});
