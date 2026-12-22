'use strict';

const byId = id => document.getElementById(id);
const device = byId('device');
const compare = byId('compare');
const periods = [...document.querySelectorAll('#periods button')];
const canvases = [...document.querySelectorAll('canvas')];
const groups = [
  [
    ['sht3x_temp_c100', 'SHT3X 気温', '℃', '#b54414'],
    ['sht3x_humidity_rh100', 'SHT3X 湿度', '%RH', '#1762bc'],
    ['scd40_temp_c100', 'SCD40 気温', '℃', '#883470'],
    ['qmp6988_temp_c100', 'QMP6988 気温', '℃', '#956900'],
    ['scd40_humidity_rh100', 'SCD40 湿度', '%RH', '#007967'],
  ],
  [
    ['scd40_co2_ppm', 'CO₂', 'ppm', '#08766a'],
    ['sgp30_eco2_ppm', 'eCO₂', 'ppm', '#8053ac'],
  ],
  [['sgp30_tvoc_ppb', 'TVOC', 'ppb', '#a34868']],
  [['qmp6988_pressure_pa', '気圧', 'hPa', '#345d91']],
];
let period = '24h';
let data;
let pending;
let timer;

function value(row, key) {
  if (row?.[key] == null) return null;
  return row[key] / (key.endsWith('100') || key.endsWith('_pa') ? 100 : 1);
}

function current() {
  const stamp = data?.last_received_at;
  byId('received').textContent = stamp == null ? '—' :
    new Date(stamp * 1000).toLocaleString('ja-JP', { timeZone: data.timezone }) + ' ' + data.timezone;
  const metrics = [groups[0][0], groups[0][1], groups[1][0], groups[2][0], groups[3][0]];
  byId('metrics').replaceChildren(...metrics.map(([key, name, unit]) => {
    const cell = document.createElement('div');
    const label = document.createElement('dt');
    const number = document.createElement('dd');
    const suffix = document.createElement('small');
    label.textContent = name.replace('SHT3X ', '');
    const n = value(data?.latest, key);
    number.textContent = n === null ? '—' : n.toFixed(unit === '℃' || unit === '%RH' || unit === 'hPa' ? 2 : 0);
    suffix.textContent = unit;
    number.append(suffix);
    cell.append(label, number);
    return cell;
  }));
}

function plot(canvas, series) {
  const width = canvas.clientWidth, height = canvas.clientHeight;
  const ratio = window.devicePixelRatio || 1;
  canvas.width = Math.round(width * ratio);
  canvas.height = Math.round(height * ratio);
  const ctx = canvas.getContext('2d');
  ctx.scale(ratio, ratio);
  ctx.font = '11px system-ui';
  ctx.fillStyle = '#52676a';
  ctx.textAlign = 'center';
  const units = [...new Set(series.map(item => item[2]))];
  const left = 53, right = width - (units.length > 1 ? 48 : 21);
  const top = 14, bottom = height - 26;
  const points = data?.points ?? [];
  const lines = series.map(([key, label, unit, color]) => ({
    label, unit, color, values: points.map(row => value(row, key)),
  }));
  canvas.nextElementSibling.replaceChildren(...lines.map(line => {
    const tag = document.createElement('span');
    tag.textContent = line.label + ' (' + line.unit + ')';
    tag.style.color = line.color;
    return tag;
  }));
  if (!lines.some(line => line.values.some(v => v !== null))) {
    ctx.fillText('この期間に測定値がありません', width / 2, height / 2);
    return;
  }
  for (let i = 0; i <= 4; i++) {
    ctx.fillStyle = '#e3ebe9';
    ctx.fillRect(left, top + i * (bottom - top) / 4, right - left, 1);
  }
  const format = new Intl.DateTimeFormat('ja-JP', {
    timeZone: data.timezone,
    ...(['6h', '12h', '24h'].includes(period) ? { hour: '2-digit', minute: '2-digit' } : { month: 'numeric', day: 'numeric' }),
  });
  const ticks = width < 400 ? 3 : 5;
  ctx.fillStyle = '#52676a';
  for (let i = 0; i <= ticks; i++) {
    const t = data.start + i * (data.end - data.start) / ticks;
    ctx.fillText(format.format(t * 1000), left + i * (right - left) / ticks, height - 5);
  }
  units.forEach((unit, axis) => {
    const selected = lines.filter(line => line.unit === unit);
    const values = selected.flatMap(line => line.values).filter(v => v !== null);
    if (!values.length) return;
    const low = Math.min(...values), high = Math.max(...values);
    const pad = Math.max((high - low) * 0.08, 0.2);
    const span = high - low + 2 * pad;
    ctx.textAlign = axis ? 'left' : 'right';
    ctx.fillStyle = units.length > 1 ? selected[0].color : '#52676a';
    for (let i = 0; i <= 4; i++) {
      const tick = high + pad - span * i / 4;
      ctx.fillText(tick.toFixed(span >= 10 ? 0 : 1), axis ? right + 6 : left - 6,
                   top + i * (bottom - top) / 4 + 4);
    }
    for (const line of selected) {
      ctx.lineWidth = 1.8;
      ctx.strokeStyle = ctx.fillStyle = line.color;
      ctx.beginPath();
      let previous = null;
      line.values.forEach((n, index) => {
        if (n === null) {
          previous = null;
          return;
        }
        const t = points[index].bucket;
        const x = left + Math.max(0, t - data.start) / (data.end - data.start) * (right - left);
        const y = bottom - (n - low + pad) / span * (bottom - top);
        // 行ごと欠けた区間も、系列だけが欠けた区間も橋渡ししない。
        if (previous !== null && t - previous === data.step) {
          ctx.lineTo(x, y);
        } else {
          ctx.moveTo(x, y);
          ctx.fillRect(x - 1.5, y - 1.5, 3, 3);
        }
        previous = t;
      });
      ctx.stroke();
    }
  });
}

function redraw() {
  canvases.forEach((canvas, i) => plot(canvas, i === 0 && !compare.checked ? groups[0].slice(0, 2) : groups[i]));
}

async function refresh() {
  clearTimeout(timer);
  pending?.abort();
  const request = pending = new AbortController();
  const query = new URLSearchParams({ period });
  if (device.value && !device.disabled) query.set('device', device.value);
  byId('refresh').disabled = true;
  byId('status').textContent = '読み込み中…';
  try {
    const response = await fetch('data.php?' + query, { signal: request.signal });
    if (!response.ok) throw new Error();
    const result = await response.json();
    if (request !== pending) return;
    data = result;
    device.replaceChildren(...data.devices.map(name => new Option(name, name)));
    device.disabled = data.device === null;
    if (data.device !== null) device.value = data.device;
    else device.add(new Option('未登録', ''));
    byId('interval').textContent = (data.step / 60) + '分平均';
    byId('status').textContent = data.latest ? '' : 'まだ記録がありません。';
    current();
    redraw();
  } catch {
    if (request !== pending) return;
    data = null;
    current();
    redraw();
    byId('status').textContent = '記録を取得できません。認証と接続を確認して更新してください。';
  } finally {
    if (request === pending) {
      byId('refresh').disabled = false;
      timer = setTimeout(refresh, (data?.step ?? 60) * 1000);
    }
  }
}

for (const canvas of canvases) {
  const legend = document.createElement('div');
  legend.className = 'legend';
  canvas.after(legend);
}
for (const button of periods) {
  button.onclick = () => {
    period = button.value;
    periods.forEach(item => item.setAttribute('aria-pressed', String(item === button)));
    refresh();
  };
}
device.onchange = refresh;
compare.onchange = redraw;
byId('refresh').onclick = refresh;
window.addEventListener('resize', redraw);
refresh();
