<?php
declare(strict_types=1);

require_once dirname(__DIR__) . '/src/bootstrap.php';
viewerConfig();
header('Content-Type: text/html; charset=UTF-8');
header("Content-Security-Policy: default-src 'self'; base-uri 'none'; frame-ancestors 'none'");
?>
<!doctype html>
<html lang="ja">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width,initial-scale=1">
  <title>環境記録 | AtomS3</title>
  <link rel="stylesheet" href="style.css">
  <script src="dashboard.js" defer></script>
</head>
<body>
<main>
  <header>
    <h1><svg viewBox="0 0 32 32" aria-hidden="true"><rect width="32" height="32" rx="9" fill="#11665b"/><path d="M5 17h5l4-9 5 16 3-7h5" fill="none" stroke="white" stroke-width="2.2" stroke-linejoin="round"/></svg>環境記録 <small>AtomS3</small></h1>
    <div class="actions">
      <label>端末 <select id="device" disabled><option>未選択</option></select></label>
      <button id="refresh">更新</button>
    </div>
  </header>
  <p id="status" role="status">読み込み中…</p>
  <section id="current" aria-label="現在値">
    <div class="bar"><h2>現在値</h2><span>最終受信 <time id="received">—</time></span></div>
    <dl id="metrics"></dl>
  </section>
  <div class="bar history">
    <h2>推移 <small id="interval"></small></h2>
    <div id="periods" role="group" aria-label="表示期間">
      <button value="6h" aria-pressed="false">6時間</button>
      <button value="12h" aria-pressed="false">12時間</button>
      <button value="24h" aria-pressed="true">24時間</button>
      <button value="7d" aria-pressed="false">7日</button>
      <button value="30d" aria-pressed="false">30日</button>
    </div>
  </div>
  <section id="charts" aria-label="期間別の平均値">
    <article>
      <div class="bar"><h3>気温・湿度</h3><label><input type="checkbox" id="compare">他センサーと比較</label></div>
      <canvas aria-label="気温と湿度の推移"></canvas>
    </article>
    <article><h3>CO₂・eCO₂</h3><canvas aria-label="CO₂とeCO₂の推移"></canvas></article>
    <article><h3>TVOC</h3><canvas aria-label="TVOCの推移"></canvas></article>
    <article><h3>気圧</h3><canvas aria-label="気圧の推移"></canvas></article>
  </section>
  <footer>欠測は空白で表示します。気温・湿度の現在値は SHT3X の測定値です。</footer>
</main>
</body>
</html>
