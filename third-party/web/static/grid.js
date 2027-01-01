// Lưới trên thẻ Trực tiếp: chọn số ô, sang trang, bấm đúp để phóng to một camera.
// Camera không hiện thì trình duyệt ngừng tải hình của nó, còn Jetson vẫn ghi bình thường.

const SIZES = [0, 1, 2, 4, 6, 9, 16];       // 0 là hiện tất cả
let gridSize = Number(localStorage.getItem('grid'));
if (!SIZES.includes(gridSize)) gridSize = 0;
let gridPage = 0;
let beforeZoom = null;                       // lưới trước khi bấm đúp, để bấm lần nữa thì quay lại

const runningCameras = () => cameras.filter((c) => c.state !== 'Stopped');

const sizeButtons = SIZES.map((n) => {
  const button = element('button', '', n ? `${n} ô` : 'Tất cả');
  button.type = 'button';
  button.onclick = () => {
    gridPage = n ? Math.floor(gridPage * gridSize / n) : 0;        // giữ camera đầu tiên đang xem ở lại màn hình
    gridSize = n;
    beforeZoom = null;
    localStorage.setItem('grid', n);
    showTab();
  };
  return button;
});
$('sizes').append(...sizeButtons);

function turnPage(step) {
  gridPage += step;
  beforeZoom = null;
  showTab();
}
$('prevPage').onclick = () => turnPage(-1);
$('nextPage').onclick = () => turnPage(1);

function toggleZoom(name) {
  if (gridSize !== 1) {
    beforeZoom = { gridSize, gridPage };
    gridSize = 1;
    gridPage = runningCameras().findIndex((c) => c.name === name);
  } else {
    ({ gridSize, gridPage } = beforeZoom || { gridSize: 0, gridPage: 0 });
    beforeZoom = null;
  }
  showTab();
}

// Chọn các camera được hiện ở trang này và vẽ lại thanh điều khiển
function visibleCameras() {
  const running = runningCameras();
  const pages = gridSize ? Math.max(1, Math.ceil(running.length / gridSize)) : 1;
  gridPage = Math.max(0, Math.min(gridPage, pages - 1));       // camera bị xóa hoặc tắt thì số trang giảm
  const visible = gridSize ? running.slice(gridPage * gridSize, (gridPage + 1) * gridSize) : running;

  sizeButtons.forEach((button, i) => button.setAttribute('aria-pressed', SIZES[i] === gridSize));
  $('pager').hidden = pages === 1;
  $('pageNumber').textContent = `Trang ${gridPage + 1}/${pages}`;
  $('prevPage').disabled = gridPage === 0;
  $('nextPage').disabled = gridPage === pages - 1;

  const hidden = running.filter((c) => !visible.includes(c));
  const lost = hidden.filter((c) => c.state !== 'Online').map((c) => c.name);
  $('gridInfo').textContent = !hidden.length ? ''
    : `${hidden.length} camera không hiện vẫn đang chạy` + (lost.length ? `, trừ ${lost.join(', ')} không có hình` : '');
  $('gridInfo').classList.toggle('error', lost.length > 0);
  return visible;
}
