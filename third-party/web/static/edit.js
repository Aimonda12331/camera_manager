// Thêm và xóa camera. Thay đổi được camera_manager lưu vào file cấu hình.

const addDialog = $('addDialog');
const addForm = $('addForm');

// Mục nằm trong fieldset bị tắt thì FormData bỏ qua, nên API chỉ nhận đúng các mục của loại đang chọn
function showType() {
  for (const set of addForm.querySelectorAll('fieldset')) {
    set.hidden = set.disabled = set.dataset.type !== addForm.type.value;
  }
}
addForm.type.onchange = showType;

// Nút con mắt: hiện hoặc ẩn mật khẩu camera đang gõ
function showPassword(show) {
  const button = $('showPassword');
  addForm.password.type = show ? 'text' : 'password';
  button.setAttribute('aria-pressed', show);
  button.title = show ? 'Ẩn mật khẩu' : 'Hiện mật khẩu';
}
$('showPassword').onclick = () => showPassword(addForm.password.type === 'password');

$('addCamera').onclick = () => {
  showType();
  addDialog.showModal();
};
$('addCancel').onclick = () => addDialog.close();
addDialog.onclose = () => {          // gồm cả phím Esc. Xóa mật khẩu camera khỏi trang
  addForm.reset();
  showPassword(false);
  $('addError').textContent = '';
};

addForm.onsubmit = async (event) => {
  event.preventDefault();
  const button = addForm.querySelector('.primary');
  button.disabled = true;
  $('addError').textContent = '';
  try {
    await api('POST', '/api/cameras', new URLSearchParams(new FormData(addForm)));
    addDialog.close();
    refresh();
  } catch (e) {
    $('addError').textContent = e.message;
  }
  button.disabled = false;
};

const removing = new Set();          // ô camera được vẽ lại khi nó tắt, nên phải nhớ ở đây

function removeButton(name) {
  const button = iconButton('trash', removing.has(name) ? 'Đang xóa...' : 'Xóa camera', 'danger');
  button.disabled = removing.has(name);
  button.onclick = async () => {
    if (!confirm(`Xóa ${name}? Camera này sẽ ngừng ghi hình và bị gỡ khỏi cấu hình.\n\n` +
                 'Bản ghi cũ vẫn còn trên Jetson tới khi quá hạn, nhưng web không tìm thấy chúng nữa.')) return;
    removing.add(name);
    button.disabled = true;
    setIcon(button, 'trash', 'Đang xóa...');
    try {
      await api('DELETE', `/api/cameras/${encodeURIComponent(name)}`);
    } catch (e) {
      alert(`${name}: ${e.message}`);
    }
    removing.delete(name);
    button.disabled = false;
    setIcon(button, 'trash', 'Xóa camera');
    if ($('login').hidden) refresh();
  };
  return button;
}

onCameras.push((tab) => { $('addCamera').hidden = tab !== 'live'; });
