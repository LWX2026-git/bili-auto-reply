/* ===== 鲸鱼娘 · 前端逻辑 ===== */

const $ = (id) => document.getElementById(id);
const qs = (s, r = document) => r.querySelector(s);
const qsa = (s, r = document) => Array.from(r.querySelectorAll(s));

let CONFIG = {};
let STATE = {};
let pending = new Map();
let reqSeq = 0;
let qrTimer = null;
let qrKey = "";
let curMemKey = "";
let logs = [];

/* ---------- 桥接 ---------- */

function call(method, params = {}) {
  return new Promise((resolve, reject) => {
    const id = 'r' + (++reqSeq);
    pending.set(id, { resolve, reject });
    try {
      // 直接投对象，不要 JSON.stringify：传字符串时 C++ 侧拿到的是被再包一层的
      // JSON 字符串字面量，解析出来是 string 而不是 object。
      window.chrome.webview.postMessage({ id, method, params });
    } catch (e) {
      pending.delete(id);
      reject(e);
    }
    setTimeout(() => {
      if (pending.has(id)) {
        pending.delete(id);
        reject(new Error('请求超时：' + method));
      }
    }, 120000);
  });
}

window.chrome?.webview?.addEventListener('message', (ev) => {
  const msg = ev.data;
  if (!msg || !msg.type) return;
  if (msg.type === 'resp') {
    const p = pending.get(msg.id);
    if (!p) return;
    pending.delete(msg.id);
    if (msg.ok) p.resolve(msg.data || {});
    else p.reject(new Error(msg.error || '未知错误'));
    return;
  }
  if (msg.type === 'log') {
    onLiveLog(msg.level, msg.msg);
    return;
  }
  if (msg.type === 'state') {
    onEngineState(msg.data || {});
    return;
  }
});

/* ---------- Toast ---------- */

function toast(text, kind = '') {
  const el = document.createElement('div');
  el.className = 'toast ' + kind;
  el.textContent = text;
  $('toastWrap').appendChild(el);
  setTimeout(() => {
    el.classList.add('out');
    setTimeout(() => el.remove(), 320);
  }, 2600);
}

/* ---------- 气泡 ---------- */

function spawnBubbles() {
  const wrap = $('bubbles');
  const n = 14;
  for (let i = 0; i < n; i++) {
    const b = document.createElement('div');
    b.className = 'bubble';
    const size = 6 + Math.random() * 22;
    b.style.width = size + 'px';
    b.style.height = size + 'px';
    b.style.left = (Math.random() * 100) + '%';
    b.style.animationDuration = (14 + Math.random() * 18) + 's';
    b.style.animationDelay = (-Math.random() * 22) + 's';
    b.style.setProperty('--dx', (Math.random() * 80 - 40) + 'px');
    wrap.appendChild(b);
  }
}

/* ---------- 按钮光效 ---------- */

document.addEventListener('pointermove', (e) => {
  const btn = e.target.closest?.('.btn');
  if (!btn) return;
  const r = btn.getBoundingClientRect();
  btn.style.setProperty('--mx', ((e.clientX - r.left) / r.width * 100) + '%');
  btn.style.setProperty('--my', ((e.clientY - r.top) / r.height * 100) + '%');
});

/* ---------- 标题栏 ---------- */

$('btnMin').onclick = () => call('win.min');
$('btnMax').onclick = () => call('win.max');
$('btnClose').onclick = () => call('win.close');
$('titlebar').addEventListener('dblclick', (e) => {
  if (e.target.closest('.tb-btn')) return;
  call('win.max');
});

/* ---------- 导航 ---------- */

qsa('.nav-item').forEach((btn) => {
  btn.onclick = () => {
    qsa('.nav-item').forEach((b) => b.classList.remove('active'));
    btn.classList.add('active');
    const page = btn.dataset.page;
    qsa('.page').forEach((p) => p.classList.remove('active'));
    const el = $('page-' + page);
    if (el) el.classList.add('active');
    if (page === 'memory') refreshMemory();
    if (page === 'logs') refreshLogs();
    if (page === 'sensitive') refreshSensitive();
    if (page === 'post') refreshPost();
  };
});

/* ---------- 登录：标签页 ---------- */

qsa('#loginTabs .tab').forEach((tab) => {
  tab.onclick = () => {
    qsa('#loginTabs .tab').forEach((t) => t.classList.remove('active'));
    tab.classList.add('active');
    const name = tab.dataset.tab;
    $('panelQr').classList.toggle('active', name === 'qr');
    $('panelCookie').classList.toggle('active', name === 'cookie');
    if (name === 'qr' && !qrKey) startQr();
  };
});

$('btnCookieHelp').onclick = () => {
  $('cookieHelp').classList.toggle('show');
};

/* ---------- 二维码登录 ---------- */

function drawQr(text) {
  const canvas = $('qrCanvas');
  const box = 220;
  const qr = qrcode(0, 'M');
  qr.addData(text);
  qr.make();
  const count = qr.getModuleCount();
  const cell = Math.floor(box / count);
  const size = cell * count;
  const ctx = canvas.getContext('2d');
  canvas.width = size;
  canvas.height = size;
  ctx.fillStyle = '#ffffff';
  ctx.fillRect(0, 0, size, size);
  ctx.fillStyle = '#0b0f19';
  for (let r = 0; r < count; r++) {
    for (let c = 0; c < count; c++) {
      if (qr.isDark(r, c)) ctx.fillRect(c * cell, r * cell, cell, cell);
    }
  }
  canvas.classList.add('show');
  $('qrPlaceholder').classList.add('hide');
}

async function startQr() {
  if (qrTimer) { clearInterval(qrTimer); qrTimer = null; }
  qrKey = '';
  $('qrCanvas').classList.remove('show');
  $('qrPlaceholder').classList.remove('hide');
  $('qrHint').textContent = '正在获取二维码…';
  $('qrHint').className = 'qr-hint';
  $('loginError').textContent = '';

  try {
    const r = await call('bili.qr');
    if (!r.ok) {
      $('qrHint').textContent = r.error || '获取失败';
      $('qrPlaceholder').innerHTML = '<span style="color:#c66">获取二维码失败，点下面换一张</span>';
      return;
    }
    qrKey = r.qrcodeKey;
    drawQr(r.url);
    $('qrHint').textContent = '用手机 B 站 → 我的 → 扫一扫';
    pollQr();
  } catch (e) {
    $('qrHint').textContent = e.message;
  }
}

function pollQr() {
  if (qrTimer) clearInterval(qrTimer);
  qrTimer = setInterval(async () => {
    if (!qrKey) return;
    try {
      const r = await call('bili.poll', { key: qrKey });
      if (r.state === 'waiting') {
        $('qrHint').textContent = '用手机 B 站 → 我的 → 扫一扫';
        $('qrHint').className = 'qr-hint';
      } else if (r.state === 'scanned') {
        $('qrHint').textContent = '已扫描，请在手机上确认登录';
        $('qrHint').className = 'qr-hint scan';
      } else if (r.state === 'expired') {
        clearInterval(qrTimer);
        qrTimer = null;
        $('qrHint').textContent = '二维码已过期，点下面换一张';
        $('qrHint').className = 'qr-hint';
        $('qrCanvas').classList.remove('show');
        $('qrPlaceholder').classList.remove('hide');
      } else if (r.state === 'ok') {
        clearInterval(qrTimer);
        qrTimer = null;
        $('qrHint').textContent = '登录成功！';
        $('qrHint').className = 'qr-hint ok';
        $('spout').classList.add('on');
        setTimeout(() => $('spout').classList.remove('on'), 1200);
        toast('登录成功，' + (r.uname || ''), 'ok');
        setTimeout(enterMain, 700);
      } else {
        clearInterval(qrTimer);
        qrTimer = null;
        $('loginError').textContent = r.error || '登录失败';
      }
    } catch (e) {
      clearInterval(qrTimer);
      qrTimer = null;
      $('loginError').textContent = e.message;
    }
  }, 2200);
}

$('btnQrRefresh').onclick = () => startQr();

/* ---------- Cookie 登录 ---------- */

$('btnCookieLogin').onclick = async () => {
  const cookie = $('cookieInput').value.trim();
  if (!cookie) { $('loginError').textContent = '先粘贴 Cookie 哦'; return; }
  $('loginError').textContent = '';
  const btn = $('btnCookieLogin');
  btn.disabled = true;
  btn.textContent = '登录中…';
  try {
    const r = await call('bili.loginCookie', { cookie });
    if (r.ok) {
      toast('登录成功，' + (r.uname || ''), 'ok');
      $('spout').classList.add('on');
      setTimeout(() => $('spout').classList.remove('on'), 1200);
      setTimeout(enterMain, 500);
    } else {
      $('loginError').textContent = r.error || '登录失败';
    }
  } catch (e) {
    $('loginError').textContent = e.message;
  } finally {
    btn.disabled = false;
    btn.textContent = '用 Cookie 登录';
  }
};

/* ---------- 进入主界面 ---------- */

function enterMain() {
  $('loginScreen').classList.add('hidden');
  $('mainScreen').classList.remove('hidden');
  loadConfig();
  refreshStats();
  refreshLogs();
}

/* ---------- 配置 ---------- */

const CFG_FIELDS = {
  pollInterval: 'num', replyGap: 'num', maxPerHour: 'num', maxRetry: 'num',
  retryDelay: 'num', notifyAfterRetry: 'bool',
  enableComment: 'bool', enableMention: 'bool', enableDm: 'bool',
  commentMaxLen: 'num', dmMaxLen: 'num', minReplyLen: 'num',
  aiApiKey: 'str', aiModel: 'str', aiBaseUrl: 'str',
  aiTemperature: 'num', aiMaxTokens: 'num',
  memoryEnabled: 'bool', memoryTurns: 'num',
  dryRun: 'bool', logRetainDays: 'num', autoStart: 'bool',
  systemPrompt: 'str',
};

function fillConfig(cfg) {
  CONFIG = cfg || {};
  for (const [key, kind] of Object.entries(CFG_FIELDS)) {
    const el = $('cfg' + key.charAt(0).toUpperCase() + key.slice(1));
    if (!el) continue;
    const v = CONFIG[key];
    if (kind === 'bool') el.checked = !!v;
    else el.value = (v === undefined || v === null) ? '' : v;
  }
  // 列表类
  $('cfgIgnoreUsers').value = (CONFIG.ignoreUsers || []).join('\n');
  $('cfgIgnoreKeywords').value = (CONFIG.ignoreKeywords || []).join('\n');
  $('cfgWhitelistUsers').value = (CONFIG.whitelistUsers || []).join('\n');
  // 头像
  if (CONFIG.selfFace) $('avatar').src = CONFIG.selfFace;
  if (CONFIG.selfName) $('uname').textContent = CONFIG.selfName;
}

async function loadConfig() {
  try {
    const r = await call('cfg.get');
    fillConfig(r.config || {});
    if (CONFIG.selfName) {
      $('uname').textContent = CONFIG.selfName;
      $('pstate').textContent = '在线';
      $('pstate').classList.add('online');
    }
  } catch (e) {
    toast('读取设置失败：' + e.message, 'err');
  }
}

function collectConfig() {
  const patch = {};
  for (const [key, kind] of Object.entries(CFG_FIELDS)) {
    const el = $('cfg' + key.charAt(0).toUpperCase() + key.slice(1));
    if (!el) continue;
    if (kind === 'bool') patch[key] = el.checked;
    else if (kind === 'num') {
      const n = parseFloat(el.value);
      patch[key] = isNaN(n) ? 0 : n;
    } else patch[key] = el.value;
  }
  const splitLines = (v) => v.split('\n').map((s) => s.trim()).filter(Boolean);
  patch.ignoreUsers = splitLines($('cfgIgnoreUsers').value);
  patch.ignoreKeywords = splitLines($('cfgIgnoreKeywords').value);
  patch.whitelistUsers = splitLines($('cfgWhitelistUsers').value);
  return patch;
}

$('btnSaveCfg').onclick = async () => {
  const patch = collectConfig();
  try {
    const r = await call('cfg.set', patch);
    fillConfig(r.config || {});
    // 开机自启要真的写注册表
    if (patch.autoStart !== undefined) {
      const a = await call('autostart.set', { enable: patch.autoStart ? 1 : 0 });
      if (!a.ok) toast('开机自启设置失败', 'err');
      else toast(patch.autoStart ? '已设置开机自启' : '已关闭开机自启', 'ok');
    }
    toast('设置已保存', 'ok');
  } catch (e) {
    toast('保存失败：' + e.message, 'err');
  }
};

$('btnResetCfg').onclick = async () => {
  if (!confirm('恢复默认设置？API 密钥和登录状态会保留。')) return;
  try {
    const r = await call('cfg.reset');
    fillConfig(r.config || {});
    toast('已恢复默认', 'ok');
  } catch (e) {
    toast('操作失败：' + e.message, 'err');
  }
};

$('btnAiPing').onclick = async () => {
  const out = $('aiPingResult');
  out.className = 'inline-result';
  out.textContent = '测试中…';
  // 先保存密钥，否则测试用的还是旧值
  try {
    await call('cfg.set', collectConfig());
    const r = await call('ai.ping');
    if (r.ok) {
      out.className = 'inline-result ok';
      out.textContent = '连通正常，模型回了：' + (r.text || '').slice(0, 40);
    } else {
      out.className = 'inline-result err';
      out.textContent = '失败：' + (r.error || '未知错误');
    }
  } catch (e) {
    out.className = 'inline-result err';
    out.textContent = '失败：' + e.message;
  }
};

/* ---------- 引擎 ---------- */

$('btnStart').onclick = async () => {
  try {
    await call('cfg.set', collectConfig());
    const r = await call('engine.start');
    if (r.ok) {
      toast('托管已启动', 'ok');
      $('btnStart').disabled = true;
      $('btnStop').disabled = false;
      setEnginePill('on', '运行中');
    }
  } catch (e) {
    toast('启动失败：' + e.message, 'err');
  }
};

$('btnStop').onclick = async () => {
  try {
    await call('engine.stop');
    toast('已停止托管', 'warn');
    $('btnStart').disabled = false;
    $('btnStop').disabled = true;
    setEnginePill('', '已停止');
  } catch (e) {
    toast('停止失败：' + e.message, 'err');
  }
};

$('btnTick').onclick = async () => {
  toast('正在跑一轮…');
  try {
    await call('engine.tick');
    refreshStats();
  } catch (e) {
    toast('执行失败：' + e.message, 'err');
  }
};

$('btnOpenData').onclick = () => call('shell.open', { what: 'data' });

function setEnginePill(kind, text) {
  const pill = $('enginePill');
  pill.className = 'engine-pill' + (kind ? ' ' + kind : '');
  $('engineText').textContent = text;
}

/* ---------- 下次轮询倒计时 ---------- */

// nextTickAt 是引擎给的绝对秒级时间戳，这里只负责把它画成 mm:ss 并平滑收条。
// 前端自己每秒减一次，避免只靠 8 秒轮询导致数字一跳一跳。
let cdNextAt = 0;      // 目标时间戳（秒）
let cdSpan = 0;        // 本轮总时长（秒），用来算进度条
let cdTimer = null;

function fmtCd(sec) {
  if (sec < 0) sec = 0;
  const m = Math.floor(sec / 60);
  const s = sec % 60;
  return String(m).padStart(2, '0') + ':' + String(s).padStart(2, '0');
}

function renderCountdown() {
  const box = $('countdownBox');
  const label = $('cdLabel');
  const time = $('cdTime');
  const bar = $('cdBar');
  if (!box) return;

  // 正在回复时优先显示进度，倒计时让位
  const busy = STATE && STATE.state === 'working';
  if (busy) {
    const idx = STATE.curIdx || 0;
    const total = STATE.curTotal || 0;
    box.className = 'countdown-box busy';
    label.textContent = STATE.curWho ? ('正在回复 · ' + STATE.curWho) : '正在回复';
    time.textContent = '（' + idx + '/' + (total || '?') + '）';
    if (bar) bar.style.transform = total > 0 ? 'scaleX(' + (idx / total) + ')' : 'scaleX(1)';
    return;
  }

  if (!cdNextAt) {
    box.className = 'countdown-box idle';
    label.textContent = '下次轮询';
    time.textContent = '--:--';
    if (bar) bar.style.transform = 'scaleX(0)';
    return;
  }

  const left = Math.round(cdNextAt - Date.now() / 1000);
  if (left <= 0) {
    // 已经到点了但引擎还没推新状态，说明正在拉消息
    box.className = 'countdown-box active';
    label.textContent = '下次轮询';
    time.textContent = '即将开始';
    if (bar) bar.style.transform = 'scaleX(0)';
    return;
  }
  box.className = 'countdown-box active';
  label.textContent = '下次轮询';
  time.textContent = fmtCd(left);
  if (bar) {
    const ratio = cdSpan > 0 ? Math.max(0, Math.min(1, left / cdSpan)) : 0;
    bar.style.transform = 'scaleX(' + ratio + ')';
  }
}

function updateCountdownFrom(s) {
  if (!s) return;
  const now = Math.round(Date.now() / 1000);
  if (s.nextTickAt && s.nextTickAt > now - 2) {
    // 目标变了才重算总时长，否则进度条会随每次刷新抖动
    if (Math.abs(s.nextTickAt - cdNextAt) > 1) {
      cdNextAt = s.nextTickAt;
      cdSpan = s.lastTickAt ? (s.nextTickAt - s.lastTickAt) : 0;
      if (cdSpan <= 0 || cdSpan > 3600) cdSpan = 90;
    }
  } else if (s.state === 'stopped' || s.state === 'idle') {
    // idle 且没有下一次时间 = 引擎没在跑
    if (!s.running) { cdNextAt = 0; cdSpan = 0; }
  } else if (s.running && s.nextTickAt) {
    cdNextAt = s.nextTickAt;
  }
  renderCountdown();
}

if (!cdTimer) {
  cdTimer = setInterval(renderCountdown, 1000);
}

function onEngineState(s) {
  STATE = s;
  const running = s.state && s.state !== 'stopped' && s.state !== 'idle';
  if (s.state === 'working') setEnginePill('working', '处理中');
  else if (s.state === 'polling') setEnginePill('on', '检查消息');
  else if (s.state === 'error') setEnginePill('err', '出错');
  else if (s.state === 'idle') setEnginePill('on', '待命中');
  else if (s.state === 'stopped') setEnginePill('', '已停止');

  updateCountdownFrom(s);

  if (typeof s.repliedAll === 'number') $('statRepliedAll').textContent = s.repliedAll;
  else if (typeof s.replied === 'number') $('statRepliedAll').textContent = s.replied;
  if (typeof s.sentToday === 'number') $('statSentToday').textContent = s.sentToday;
  if (typeof s.failedAll === 'number') $('statFailedAll').textContent = s.failedAll;
  else if (typeof s.failed === 'number') $('statFailedAll').textContent = s.failed;
  if (Array.isArray(s.queue)) {
    $('statQueue').textContent = s.queue.length;
    renderQueue(s.queue);
  }
  if (Array.isArray(s.recent)) renderRecent(s.recent);
}

function renderQueue(items) {
  const box = $('queueList');
  if (!items.length) { box.innerHTML = '<div class="empty">队列是空的</div>'; return; }
  box.innerHTML = items.map((it) => `
    <div class="ritem">
      <span class="badge ${it.kind === 'dm' ? 'preview' : 'sent'}">${kindLabel(it.kind)}</span>
      <div class="rbody">
        <div class="rwho">${esc(it.name || '?')}</div>
        <div class="rtext">${esc((it.text || '').slice(0, 160))}</div>
      </div>
    </div>`).join('');
}

function renderRecent(items) {
  const box = $('recentList');
  if (!items.length) { box.innerHTML = '<div class="empty">还没有处理记录</div>'; return; }
  box.innerHTML = items.slice(0, 20).map((it) => `
    <div class="ritem">
      <span class="badge ${it.status || ''}">${statusLabel(it.status)}</span>
      <div class="rbody">
        <div class="rwho">${esc(it.name || '?')} <span style="color:#5d6f8e;font-weight:400;font-size:11px">${kindLabel(it.kind)}</span></div>
        <div class="rtext">${esc((it.text || '').slice(0, 180))}</div>
        ${it.note ? `<div class="rnote">${esc(it.note)}</div>` : ''}
      </div>
    </div>`).join('');
}

function kindLabel(k) {
  return k === 'dm' ? '私信' : k === 'mention' ? '@我' : k === 'comment' ? '评论' : '消息';
}
function statusLabel(s) {
  return s === 'sent' ? '已发' : s === 'skipped' ? '跳过' : s === 'failed' ? '失败' : s === 'preview' ? '预览' : '—';
}

function esc(s) {
  return String(s == null ? '' : s)
    .replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;');
}

async function refreshStats() {
  try {
    const st = await call('engine.status');
    onEngineState(st);
    const r = await call('cfg.get');
    const cfg = r.config || {};
    if (cfg.selfName) {
      $('uname').textContent = cfg.selfName;
      if (cfg.selfFace) $('avatar').src = cfg.selfFace;
    }
    const mem = await call('mem.list');
    $('statMemory').textContent = (mem.items || []).length;
  } catch (e) { /* 静默 */ }
}

/* ---------- 实时日志 ---------- */

function onLiveLog(level, msg) {
  const box = $('liveLines');
  const line = document.createElement('div');
  line.className = 'live-line ' + level;
  const t = new Date().toTimeString().slice(0, 8);
  line.innerHTML = `<span class="lt">${t}</span>${esc(msg)}`;
  box.appendChild(line);
  while (box.children.length > 200) box.removeChild(box.firstChild);
  box.scrollTop = box.scrollHeight;
  logs.push({ level, msg, t });
}

/* ---------- 日志页 ---------- */

async function refreshLogs() {
  try {
    const r = await call('log.tail', { n: 400 });
    const lines = r.lines || [];
    renderLogLines(lines);
  } catch (e) { /* 静默 */ }
}

function renderLogLines(lines) {
  const box = $('logLines');
  const filter = $('logFilter').value;
  const html = lines
    .map((raw) => {
      // [2026-01-01 12:00:00] [LEVEL] msg
      const m = raw.match(/^\[([^\]]+)\]\s*\[([A-Z]+)\]\s*([\s\S]*)$/);
      if (!m) return `<div class="log-line"><span class="log-msg">${esc(raw)}</span></div>`;
      const [, time, lv, msg] = m;
      if (filter && lv !== filter) return '';
      return `<div class="log-line">
        <span class="log-time">${esc(time.slice(11))}</span>
        <span class="log-lv ${lv}">${lv}</span>
        <span class="log-msg">${esc(msg)}</span>
      </div>`;
    })
    .join('');
  box.innerHTML = html || '<div class="empty">没有匹配的日志</div>';
  if ($('logAutoScroll').checked) box.scrollTop = box.scrollHeight;
}

$('btnRefreshLog').onclick = refreshLogs;
$('btnOpenLog').onclick = () => call('shell.open', { what: 'log' });
$('logFilter').onchange = refreshLogs;

/* ---------- 记忆页 ---------- */

async function refreshMemory() {
  try {
    const r = await call('mem.list');
    const items = r.items || [];
    const box = $('memList');
    if (!items.length) {
      box.innerHTML = '<div class="empty">还没有记忆<br><span style="font-size:11px">回复过消息之后会自动生成</span></div>';
      return;
    }
    box.innerHTML = items.map((it) => `
      <div class="mem-item" data-key="${esc(it.key)}">
        <div class="mi-name">${esc(it.key)}</div>
        <div class="mi-meta">${esc(it.mtime || '')} · ${fmtSize(it.size)}</div>
      </div>`).join('');
    qsa('.mem-item', box).forEach((el) => {
      el.onclick = () => openMem(el.dataset.key);
    });
    if (!curMemKey && items.length) openMem(items[0].key);
  } catch (e) { /* 静默 */ }
}

function fmtSize(n) {
  if (!n) return '0 B';
  if (n < 1024) return n + ' B';
  return (n / 1024).toFixed(1) + ' KB';
}

async function openMem(key) {
  curMemKey = key;
  qsa('.mem-item').forEach((el) => el.classList.toggle('active', el.dataset.key === key));
  $('memTitle').textContent = key;
  try {
    const r = await call('mem.get', { key, turns: 200 });
    $('memText').textContent = r.text || '（空）';
  } catch (e) {
    $('memText').textContent = '读取失败：' + e.message;
  }
}

$('btnRefreshMem').onclick = refreshMemory;
$('btnOpenMem').onclick = () => call('shell.open', { what: 'mem' });

/* ---------- 敏感词页 ---------- */

async function refreshSensitive() {
  try {
    const r = await call('sens.list');
    const words = r.words || [];
    const box = $('sensTags');
    box.innerHTML = words.map((w) => `
      <span class="sens-tag">${esc(w)}<span class="x" data-w="${esc(w)}">×</span></span>`).join('');
    qsa('.sens-tag .x', box).forEach((x) => {
      x.onclick = async () => {
        try {
          const rr = await call('sens.remove', { word: x.dataset.w });
          renderSensTags(rr.words || []);
          toast('已删除「' + x.dataset.w + '」', 'ok');
        } catch (e) { toast('删除失败', 'err'); }
      };
    });
  } catch (e) { /* 静默 */ }
}

function renderSensTags(words) {
  const box = $('sensTags');
  box.innerHTML = words.map((w) => `
    <span class="sens-tag">${esc(w)}<span class="x" data-w="${esc(w)}">×</span></span>`).join('');
  qsa('.sens-tag .x', box).forEach((x) => {
    x.onclick = async () => {
      try {
        const rr = await call('sens.remove', { word: x.dataset.w });
        renderSensTags(rr.words || []);
      } catch (e) {}
    };
  });
}

$('btnAddSens').onclick = async () => {
  const w = $('newSensWord').value.trim();
  if (!w) return;
  try {
    const r = await call('sens.add', { word: w });
    renderSensTags(r.words || []);
    $('newSensWord').value = '';
    toast('已添加「' + w + '」', 'ok');
  } catch (e) { toast('添加失败', 'err'); }
};

$('newSensWord').addEventListener('keydown', (e) => {
  if (e.key === 'Enter') $('btnAddSens').click();
});

$('btnSensTest').onclick = async () => {
  const text = $('sensTestInput').value;
  const out = $('sensResult');
  try {
    const r = await call('sens.test', { text, maxLen: 480 });
    const removed = r.removed || [];
    out.innerHTML =
      `<div style="color:#8fa3c4;font-size:11px;margin-bottom:8px">` +
      `原长 ${r.origLen} 字 → 处理后 ${r.finalLen} 字` +
      (r.trimmed ? ' · <span style="color:#ffc857">已截断</span>' : '') +
      `</div>` +
      (removed.length
        ? `<div class="rm">移除：${esc(removed.join('、'))}</div>`
        : '<div style="color:#46d39a;font-size:11px">没有命中敏感词</div>') +
      `<div style="margin-top:10px;color:#dbeafd">${esc(r.text || '（空）')}</div>`;
  } catch (e) {
    out.textContent = '测试失败：' + e.message;
  }
};

$('btnRefreshSens').onclick = refreshSensitive;

/* ---------- 启动 ---------- */

async function boot() {
  spawnBubbles();
  try {
    const r = await call('app.init');
    if (r.config) CONFIG = r.config;
    const st = r.status || {};
    if (st.signedIn) {
      $('avatar').src = r.config.selfFace || st.face || '';
      $('uname').textContent = r.config.selfName || st.uname || '';
      enterMain();
      if (r.engine && r.engine.running) {
        $('btnStart').disabled = true;
        $('btnStop').disabled = false;
        setEnginePill('on', '运行中');
      } else if (r.config && r.config.autoStartRun) {
        // 配置了「启动时自动开始」，就替用户按下开始，省得每次手动点
        try {
          await call('engine.start');
          $('btnStart').disabled = true;
          $('btnStop').disabled = false;
          setEnginePill('on', '运行中');
        } catch (e) { /* 失败就让用户自己点 */ }
      }
    } else {
      startQr();
    }
  } catch (e) {
    $('loginError').textContent = '初始化失败：' + e.message;
  }
}

// 头像加载失败时换成默认图
$('avatar').addEventListener('error', () => {
  $('avatar').src = 'data:image/svg+xml;base64,' + btoa(
    '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 40 40">' +
    '<rect width="40" height="40" fill="#1b2740"/>' +
    '<circle cx="20" cy="16" r="7" fill="#4fa8ff"/>' +
    '<ellipse cx="20" cy="34" rx="12" ry="8" fill="#4fa8ff"/></svg>');
});

/* ---------- 动态发布页 ---------- */

const MAINTENANCE_TEXT =
  '大肥鱼系统又开始维护升级啦，敬请期待哦～\n\n' +
  '在此期间，可能消息不会及时回复，不过完成维护之后，我一定会一个一个回复的！\n\n' +
  '这里是 ' + (state.cfg && state.cfg.selfName ? state.cfg.selfName : 'UP主');

function setPostTag(text, cls) {
  const el = $('postStatusTag');
  if (!el) return;
  el.textContent = text;
  el.className = 'tag' + (cls ? ' ' + cls : '');
}

async function refreshPost() {
  if ($('maintenancePreview') && !$('maintenancePreview').textContent) {
    $('maintenancePreview').textContent = MAINTENANCE_TEXT;
  }
  try {
    const r = await call('report.status');
    if (r.dailyDoneToday) {
      setPostTag('今日日报已发布', 'ok');
      if ($('dailyHint')) $('dailyHint').textContent = '今天 ' + (r.lastDailyDate || '') + ' 已发过';
    } else {
      setPostTag('今日日报未发布', 'warn');
      if ($('dailyHint')) $('dailyHint').textContent = '每天 23:30 自动发布 · 现在还没发';
    }
  } catch (e) { /* 静默 */ }
}

// 字数统计（中文按字算）
function u8len(s) { return Array.from(s || '').length; }

function bindCounter(inputId, countId) {
  const inp = $(inputId), cnt = $(countId);
  if (!inp || !cnt) return;
  const upd = () => {
    const n = u8len(inp.value);
    cnt.textContent = n + ' 字';
    cnt.style.color = n > 2000 ? 'var(--err)' : '';
  };
  inp.addEventListener('input', upd);
  upd();
}

async function doPublish(kind, text) {
  if (!text || !text.trim()) { toast('内容不能为空', 'warn'); return; }
  if (u8len(text) > 2000) { toast('超过 2000 字，B站发不出去', 'err'); return; }
  const ok = await confirmBox('确认发布？', '将以「' + (state.cfg && state.cfg.selfName ? state.cfg.selfName : '当前账号') + '」的身份发一条公开动态。');
  if (!ok) return;
  try {
    const r = await call('report.publishText', { text });
    if (r.ok) {
      toast(kind + '已发布', 'ok');
      onLiveLog('INFO', '动态已发布：' + kind);
    } else {
      toast('发布失败：' + (r.error || r.message || '未知'), 'err');
      onLiveLog('ERROR', '动态发布失败：' + (r.error || ''));
    }
  } catch (e) { toast('发布失败：' + e.message, 'err'); }
}

// 生成日报草稿
$('btnBuildDaily').onclick = async () => {
  const btn = $('btnBuildDaily');
  btn.disabled = true;
  btn.textContent = '生成中…';
  try {
    const r = await call('report.buildDaily');
    if (r.ok) {
      $('dailyText').value = r.text || '';
      toast('草稿已生成，检查一下再发', 'ok');
    } else {
      toast('生成失败：' + (r.error || '未知'), 'err');
    }
  } catch (e) { toast('生成失败：' + e.message, 'err'); }
  btn.disabled = false;
  btn.textContent = '生成草稿';
};

// 发布日报（先看文本框里有没有手改过的内容）
$('btnPublishDaily').onclick = async () => {
  const text = $('dailyText').value.trim();
  if (text) {
    await doPublish('日报', text);
  } else {
    const btn = $('btnPublishDaily');
    btn.disabled = true;
    btn.textContent = '生成并发布中…';
    try {
      const r = await call('report.publishDaily', { force: 0 });
      if (r.ok && !r.skipped) {
        toast('日报已发布', 'ok');
        $('dailyText').value = r.text || '';
        refreshPost();
      } else if (r.skipped) {
        toast(r.reason || '今天已经发过了', 'warn');
      } else {
        toast('发布失败：' + (r.error || '未知'), 'err');
      }
    } catch (e) { toast('发布失败：' + e.message, 'err'); }
    btn.disabled = false;
    btn.textContent = '发布日报';
  }
};

$('btnPublishDailyForce').onclick = async () => {
  const ok = await confirmBox('强制重发日报？', '就算今天已经发过，也会再发一条。');
  if (!ok) return;
  try {
    const r = await call('report.publishDaily', { force: 1 });
    if (r.ok) {
      toast('日报已发布', 'ok');
      $('dailyText').value = r.text || '';
      refreshPost();
    } else {
      toast('发布失败：' + (r.error || '未知'), 'err');
    }
  } catch (e) { toast('发布失败：' + e.message, 'err'); }
};

// 维护公告
$('btnPublishMaintenance').onclick = async () => {
  const ok = await confirmBox('发布维护公告？', '固定文案，发出去后粉丝就知道系统在维护。');
  if (!ok) return;
  try {
    const r = await call('report.publishMaintenance');
    if (r.ok) { toast('维护公告已发布', 'ok'); onLiveLog('INFO', '维护公告已发布'); }
    else toast('发布失败：' + (r.error || '未知'), 'err');
  } catch (e) { toast('发布失败：' + e.message, 'err'); }
};

// 更新日志：生成草稿
$('btnBuildChangelog').onclick = async () => {
  const raw = $('changelogItems').value.trim();
  if (!raw) { toast('先写几条改动', 'warn'); return; }
  const changes = raw.split('\n').map((s) => s.replace(/^\s*\d+[.、)]\s*/, '').trim()).filter(Boolean);
  if (!changes.length) { toast('没解析出改动条目', 'warn'); return; }

  const btn = $('btnBuildChangelog');
  btn.disabled = true;
  btn.textContent = '生成中…';
  try {
    const r = await call('report.buildChangelog', {
      changes,
      tokenUsed: Number($('changelogTokens').value || 0),
    });
    if (r.ok) {
      $('changelogText').value = r.text || '';
      $('changelogText').dispatchEvent(new Event('input'));
      toast('草稿已生成，改完再发', 'ok');
    } else {
      toast('生成失败：' + (r.error || '未知'), 'err');
    }
  } catch (e) { toast('生成失败：' + e.message, 'err'); }
  btn.disabled = false;
  btn.textContent = '生成草稿';
};

$('btnPublishChangelog').onclick = () => doPublish('更新日志', $('changelogText').value);
$('btnPublishCustom').onclick = () => doPublish('动态', $('customPostText').value);

bindCounter('changelogText', 'changelogCount');
bindCounter('customPostText', 'customCount');

// 初始化时把公告预览填上
if ($('maintenancePreview')) $('maintenancePreview').textContent = MAINTENANCE_TEXT;

/* ---------- 通用确认框 ---------- */

function confirmBox(title, desc) {
  return new Promise((resolve) => {
    const wrap = document.createElement('div');
    wrap.className = 'modal-wrap';
    wrap.innerHTML = `
      <div class="modal">
        <h3>${esc(title)}</h3>
        <p>${esc(desc)}</p>
        <div class="modal-actions">
          <button class="btn ghost" data-a="0">取消</button>
          <button class="btn primary" data-a="1">确认</button>
        </div>
      </div>`;
    document.body.appendChild(wrap);
    requestAnimationFrame(() => wrap.classList.add('show'));
    const close = (v) => {
      wrap.classList.remove('show');
      setTimeout(() => wrap.remove(), 220);
      resolve(v);
    };
    wrap.querySelectorAll('[data-a]').forEach((b) => {
      b.onclick = () => close(b.dataset.a === '1');
    });
    wrap.onclick = (e) => { if (e.target === wrap) close(false); };
  });
}



boot();
setInterval(refreshStats, 8000);
