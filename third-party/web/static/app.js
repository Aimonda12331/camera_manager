// Phần chung: gọi server, đăng nhập, chuyển thẻ, hỏi trạng thái camera mỗi 2 giây.
// Mọi chữ lấy từ server đều gán bằng textContent, không chèn HTML.

const $ = (id) => document.getElementById(id);
let cameras = [];
let timer = null;
const onCameras = [];      // hàm của từng thẻ, gọi mỗi khi có danh sách camera mới

function element(tag, className, text) {
  const e = document.createElement(tag);
  if (className) e.className = className;
  if (text !== undefined) e.textContent = text;
  return e;
}

// Biểu tượng khai báo ở đầu index.html
function icon(name) {
  const ns = 'http://www.w3.org/2000/svg';
  const svg = document.createElementNS(ns, 'svg');
  const use = document.createElementNS(ns, 'use');
  svg.setAttribute('class', 'icon');
  svg.setAttribute('aria-hidden', 'true');
  use.setAttribute('href', '#i-' + name);
  svg.append(use);
  return svg;
}

// Đổi biểu tượng và tên của nút. Chỉ vẽ lại khi có thay đổi, vì hàm này được gọi mỗi 2 giây
function setIcon(button, name, label) {
  if (button.title === label) return;
  button.title = label;
  button.setAttribute('aria-label', label);
  button.replaceChildren(icon(name));
}

function iconButton(name, label, className = '') {
  const button = element('button', 'icon-button ' + className);
  button.type = 'button';
  setIcon(button, name, label);
  return button;
}

async function api(method, url, body) {
  let res;
  try {
    res = await fetch(url, { method, body });
  } catch (e) {
    throw new Error('Mất kết nối tới server web');
  }
  if (res.status === 401 && url !== '/api/login') showLogin();
  const data = await res.json().catch(() => ({}));
  if (!res.ok) throw new Error(data.error || `Lỗi HTTP ${res.status}`);
  return data;
}

// ---------- Đăng nhập ----------
function showLogin() {
  clearTimeout(timer);
  timer = null;
  cameras = [];
  closeAllPlayers();
  for (const dialog of document.querySelectorAll('dialog')) dialog.close();
  $('app').hidden = true;
  $('login').hidden = false;
}

function showApp() {
  $('login').hidden = true;
  $('app').hidden = false;
  showTab();
}

$('login').onsubmit = async (event) => {
  event.preventDefault();
  const form = event.target;
  const button = form.querySelector('button');
  button.disabled = true;
  $('loginError').textContent = '';
  try {
    await api('POST', '/api/login', new URLSearchParams(new FormData(form)));
    form.password.value = '';
    refresh();
  } catch (e) {
    $('loginError').textContent = e.message;
  }
  button.disabled = false;
};

$('logout').onclick = async () => {
  await api('POST', '/api/logout').catch(() => {});
  showLogin();
};

// ---------- Thẻ ----------
function currentTab() {
  return location.hash === '#recordings' ? 'recordings' : 'live';
}

function showTab() {
  const tab = currentTab();
  for (const s of document.querySelectorAll('.tab')) s.hidden = s.id !== 'tab-' + tab;
  for (const a of document.querySelectorAll('nav a')) a.classList.toggle('active', a.hash === '#' + tab);
  for (const draw of onCameras) draw(tab);
}
window.addEventListener('hashchange', showTab);

// ---------- Trạng thái ----------
async function refresh() {
  clearTimeout(timer);
  try {
    cameras = await api('GET', '/api/cameras');
    $('notice').textContent = '';
    showApp();
  } catch (e) {
    if (!$('login').hidden) return;         // vừa bị chuyển về màn hình đăng nhập
    $('app').hidden = false;
    $('notice').textContent = e.message;
  }
  clearTimeout(timer);
  timer = setTimeout(refresh, 2000);
}

async function command(camera, action) {
  try {
    await api('POST', `/api/cameras/${encodeURIComponent(camera)}/${action}`);
  } catch (e) {
    alert(`${camera}: ${e.message}`);
  }
  if ($('login').hidden) await refresh();
}

// ---------- Thanh tổng quan ở cuối trang ----------
function showSummary(id, label, value, bad) {
  $(id).replaceChildren(label, element('b', '', value));
  $(id).classList.toggle('error', bad);
}

onCameras.push(() => {
  const running = cameras.filter((c) => c.state !== 'Stopped');
  const online = running.filter((c) => c.state === 'Online');
  const writing = online.filter((c) => c.recording && c.writing !== false).length;
  const wanted = running.filter((c) => c.recording).length;
  const mbps = online.reduce((sum, c) => sum + c.mbps, 0);
  showSummary('sumOnline', 'Trực tuyến', `${online.length}/${cameras.length}`, online.length < running.length);
  showSummary('sumRecording', 'Đang ghi', `${writing}/${cameras.length}`, writing < wanted);
  showSummary('sumRate', 'Băng thông', `${mbps.toFixed(1)} Mbps`, false);
});

// ---------- Sáng / tối ----------
function setTheme(theme) {
  document.documentElement.dataset.theme = theme;
  setIcon($('theme'), theme === 'dark' ? 'sun' : 'moon', theme === 'dark' ? 'Chuyển sang nền sáng' : 'Chuyển sang nền tối');
}
setTheme(localStorage.getItem('theme') || 'dark');
$('theme').onclick = () => {
  const theme = document.documentElement.dataset.theme === 'dark' ? 'light' : 'dark';
  localStorage.setItem('theme', theme);
  setTheme(theme);
};

window.addEventListener('DOMContentLoaded', refresh);
