# サーバーの設置と運用

PHP 8.3 以上（PDO、pdo_mysql）と MySQL 8 を使う。Composer、外部フォント、CDN は不要。**CO₂ の推移や受信時刻から在宅状況を推測できるため、閲覧には Web サーバーの Basic 認証を必須とする。** 受信は独立した端末鍵で認証する。

## 公開前の準備

1. HTTPS が使え、公開ディレクトリを選べる環境を用意する。共有サーバーでも以下の相対配置を保ち、公開ルートを `server/public/` に向ける。サブパスで公開するときも公開対象はこのディレクトリの中だけに絞る。リポジトリ全体を公開しない。
2. 専用の空の DB に管理用アカウントで [schema.sql](../server/schema.sql) を1回適用する。管理画面の SQL インポートも使える。アプリ用ユーザーには devices と sensors の SELECT・INSERT・UPDATE、sensor_readings の SELECT・INSERT、events と sensor_baselines の SELECT・INSERT（sensor_baselines は UPDATE も）、互換ビュー readings の SELECT を付与する。実テーブルは InnoDB、utf8mb4。既存DBの移行は [migrations/20261220-schema-b.sql](../server/migrations/20261220-schema-b.sql)、[migrations/20261220-events.sql](../server/migrations/20261220-events.sql)、[migrations/20261220-baseline.sql](../server/migrations/20261220-baseline.sql) を管理用アカウントで順に1回ずつ適用する。PHP は接続ごとに MySQL のセッションを UTC に設定する。
   - DB を他のプロジェクトと共用する場合は、テーブル名とビュー名の先頭にプロジェクトごとの接頭辞を付けた状態で schema.sql を適用し（schema.sql 自体は接頭辞なしが正本。適用時に名前へ接頭辞を付ける）、権限も接頭辞つきの名前に対して付与する。設定の `table_prefix` に同じ接頭辞を指定する（後述）。
3. [config.example.php](../server/config.example.php) を**公開領域外**の `server/config.php` に複製する。実設定はリポジトリに登録しない。別の非公開ディレクトリに置く場合は PHP に渡す環境変数 `ENV_LOGGER_CONFIG` にそのファイルの絶対パスを指定する。設定と Basic 認証のパスワードファイルは PHP や Web サーバーの必要な実行者だけが読める権限にする。
4. 設定の `db` に MySQL 用 DSN（`mysql:host=example.com;dbname=example;charset=utf8mb4` など）、ユーザー名、パスワードを指定する。すべて空欄不可。設定は出力を伴わない PHP の配列とする。未配置、不正な設定、DB 接続・保存失敗は詳細なしの500となる。
   - `table_prefix` は DB 共用時のテーブル接頭辞で、既定は空（接頭辞なし）。使う場合は英数字とアンダースコアだけの値を指定する（例 `envlog_`）。それ以外の文字を含む値は設定エラーとして500になる。DB 側のテーブル・ビュー名と一致していないと保存・閲覧は失敗する。
5. `devices` のキーに [契約](api.md) に合う端末名を設定する。`device_id` は端末ごとに異なる整数 1〜65535、`enabled` は真偽値。端末専用の乱数を下記のように非公開の環境で生成し、小文字16進のまま `keys` 配列の1要素と端末側に設定する。秘密値を共有ログや履歴に記録しない。準備後に `enabled` を true にする。
6. `display_timezone` は既定の `UTC` または `Asia/Tokyo` などのタイムゾーン名を指定する。DB の時刻や集計区間は常に UTC。サーバーと DB の時計を正しく保つ。
7. 下記の通信制限と認証を有効にしてから公開し、動作確認する。

```sh
php -r 'echo bin2hex(random_bytes(32)), PHP_EOL;'
```

配置例では `https://example.com/env/` に `public/` を割り当てる。

```text
server/
  config.php           非公開
  src/                 非公開
  public/              この下だけが /env/ に対応
    readings.php       端末送信と時刻合わせ
    events.php         端末イベントの受信
    baseline.php       SGP30 ベースラインの保存・取得
    index.php          閲覧
    data.php           閲覧データ
    dashboard.js
    style.css
```

## 通信制限と認証

- Web サーバーで平文接続を拒否し、TLS 接続時に限り CGI 変数 `HTTPS` を `on` または `1` にする。TLS 終端が別の場合も信頼できる Web サーバー側で設定する。PHP は転送ヘッダーを参照しない。`allow_http_for_tests` は既定 false。隔離したローカル統合試験専用で、**本番で true にすることは禁止**。
- 端末認証の 401 は本文と形式を一律にし、認証の早い段階で失敗する場合もダミー鍵で HMAC を1回計算してから返す。ただし DB アクセスは認証成功後だけに行われるなど処理経路の差は残るため、応答時間の差を完全になくすものではない。署名の偽造には使えない前提で、過剰な期待をしないこと。
- 閲覧ディレクトリ全体を Basic 認証下に置き、公開ディレクトリ直下の `readings.php`、`events.php`、`baseline.php` だけを例外にする。Web サーバーでパスワードを照合し、成功した利用者を `REMOTE_USER` として PHP へ渡す。未設定・空なら閲覧 PHP は401で停止する。未検証の Authorization からも作られ得る `PHP_AUTH_USER` は認証に使わない。利用者を示す任意の HTTP ヘッダーを転送しない。
- ディレクトリ一覧を無効にし、`index.php` を既定にする。`display_errors=Off` を PHP 設定で指定する。Web サーバー、PHP の `post_max_size` は4096バイトの本文を通せるようにする。手前で拒否する場合も POST のエラー JSON と GMT の Date を維持し、応答の置換やキャッシュを避ける。重複した署名ヘッダーは手前で拒否する。
- `detail_log` は既定 false。true のとき成功した端末の数値 ID と測定時刻だけを PHP のエラーログへ出す。Web サーバーなどでも本文、署名、Authorization、鍵を記録しない。ログ・DB の容量とバックアップは設置者が管理する。自動削除はない。10秒間隔では1台あたり1日8,640測定、sensor_readings はセンサー4行ずつで1日34,560行になる。

### 共有サーバーでの例

Apache 2.4 では、公開領域外に `htpasswd` 等で閲覧用の `.htpasswd` を作る。[.htaccess.example](../server/public/.htaccess.example) を公開ディレクトリ直下の `.htaccess` に複製し、`AuthUserFile` にその絶対パスを指定する。例は HTTPS と一覧禁止を別途設定した上で使う。例のファイル自体は公開不要。

- Basic 認証とファイル認証が使え、`.htaccess` の認証設定が許可されていること（`AllowOverride AuthConfig` など）を確認する。親ディレクトリや管理画面の認証設定と重なる場合は適用範囲を確認する。
- ディレクトリ全体に `Require valid-user` を適用し、`<Files "readings.php">`、`<Files "events.php">`、`<Files "baseline.php">` 内だけ `Require all granted` で Basic 認証を免除する。照合対象はファイル名だけなので、`GET /env/readings.php?mode=timeset` と署名付き POST はどれも PHP に届く。時刻合わせの判定と署名の検証は PHP が行う。**同名ファイルも例外になるため、サブディレクトリに別の同名ファイルを置かない。**
- LiteSpeed ではプランや構成によって利用できる設定が異なる。`<Files>` 内の `Require all granted` で Basic 認証を免除できるか提供元に確認する。適用できない場合は管理画面か提供元で同じ保護範囲を設定し、静的ファイルも含めて確認できるまで公開しない。
- CGI・PHP-FPM では Web サーバーの認証成功後に限り `REMOTE_USER` が PHP に渡るか確認する。実サーバーでの受け渡しは未確認。空のままなら画面は401で閉じる。提供元に認証結果の引き渡しを確認し、`CGIPassAuth` 等による Authorization の転送や `PHP_AUTH_USER` で代用しない。

### 公開時の確認

- 未認証と誤ったパスワードの両方で`index.php`、`data.php`、`dashboard.js`、`style.css` が拒否され、正しい Basic 認証で4つとも取得できること。
- 認証なしの `GET /env/readings.php?mode=timeset` が401で、Basic 認証要求が付かず、Date と no-store を返すこと。POST の署名エラーも同じ401 JSON になること。
- 設定ファイル・ソース・パスワードファイルが URL から読めず、平文アクセスが拒否されること。

## 端末の管理

初回の正常送信で devices に登録される。名前は大文字小文字を区別する。名前と ID のどちらかだけが既存行と一致する場合は500で保存を止める。運用中の名前や ID を別端末へ使い回さない。端末を停止するには設定を無効化または削除する。過去の記録は残る。

鍵の切り替えはサーバーの配列へ新鍵を追加し、端末を新鍵に変更して成功を確認後、旧鍵を削除する。鍵未設定、本数超過、形式不正はその端末の401になる。

## 閲覧データ

`GET data.php?period=24h&device=example-device`。期間は以下の3種類で、既定は `24h`。device は任意の登録済み端末名で、省略時は devices の数値 ID が最小の端末を選ぶ。未知端末、期間の列挙外、配列の指定は400。画面は下表の集計幅ごとに再取得し、「更新」でも再取得できる。

| period | 期間 | 集計幅 | 最大点数 |
|---|---|---|---|
| 24h | 24時間 | 60秒 | 1,441 |
| 7d | 7日 | 600秒 | 1,009 |
| 30d | 30日 | 3,600秒 | 721 |

- 応答の時刻は Unix 秒。`devices` は名前の配列、`device` は選択名、`timezone` は表示用タイムゾーン。`last_received_at` は最後の成功受信時刻、`latest` は測定時刻が最大の1行（測定時刻、9項目、error_flags）。未登録なら選択名・受信時刻・現在値は null、配列は空。現在値に欠測があっても過去の値で埋めない。
- `start` から `end`（サーバー現在時刻）まで両端を含む直近の指定秒数を取得する。`step` は集計幅の秒数。`points` は区間開始時刻 `bucket` と9項目の平均値を持つ昇順配列。bucket は Unix 秒を step の倍数に切り下げた値。両端に部分区間が生じるため最大点数は期間÷幅＋1。未来の測定はその時刻までグラフには出ない。
- 単位は送信時と同じで、平均値は小数を含む。SQL の AVG は NULL を除外し、区間内の全行が NULL の系列は null。行がない区間は配列から省略する。画面はどちらでも線を切る。区間内の一部だけの欠測は平均値に隠れる。気圧は画面で hPa に換算する。
