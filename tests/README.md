# 統合テスト

Docker Compose v2（`up --wait` 対応版）、Git、Python 3.9 以上を使う。Python の追加パッケージは不要。リポジトリのルートから実行する。

```sh
python3 tests/run.py
```

初回のイメージ取得とビルドにはネットワーク接続が必要。テスト専用の Compose プロジェクトを毎回生成し、PHP 8.3 CLI に pdo_mysql を追加する。MySQL 8.4 の TCP 接続と SQL 実行をヘルスチェックで繰り返し確認し、PHP の構文検査、HTTP 起動確認、スキーマ投入、統合テストの順に進む。HTTP は 127.0.0.1 の動的ポートだけに公開し、DB は公開しない。

- DB パスワード、閲覧用パスワード、端末鍵2本は実行時に生成し、環境変数で渡す。終了時に作成したプロジェクトとボリュームを削除する。各ケースでテスト用の表を空にするため、本番 DB に向けない。
- `site.php` の平文許可はローカル試験専用。`router.php` はテスト用の Basic 認証情報を検証し、成功時だけ REMOTE_USER を渡す。実際の TLS 終端は [設置時の確認](../docs/server.md) が別途必要。
- 実 Apache（php:8.3-apache、mod_php）のサービスも併せて起動し、[.htaccess.example](../server/public/.htaccess.example) をそのまま使う。未認証では画面・データ・静的ファイルとも401になること、認証で画面が開くこと、`readings.php` は Basic 認証の例外でも PHP に届き時刻合わせが401 JSON を返すこと、署名付き POST が保存されることを確認する。さくらの実サーバーで `REMOTE_USER` が渡るかは引き続き未確認。
- `integration.py` が標準ライブラリで署名して HTTP を送り、Compose 内の mysql クライアントで保存内容を照合する。過去の集計用データは DB に直接作る。詳細出力に各テスト名と内容、総数、失敗箇所が出る。失敗時は終了コードが非ゼロになる。ブラウザーの描画は自動試験の対象外。

秘密情報の走査は Docker なしで別に実行できる。

```sh
python3 tools/scan_secrets.py
```

Git 追跡ファイルと無視されていない未追跡ファイルの作業ツリーを対象に、64桁16進、秘密鍵ヘッダー、UUID、実設定らしいファイル名を調べる。テスト用の PHP と MySQL の固定イメージ参照行だけはダイジェストを許可する。検出値は表示しない。無視対象のローカル設定は公開候補に含まれないが、強制追加した場合は検査される。履歴やステージだけに残る値、任意のパスワードや個人情報までは判別できないため、公開する差分を目視でも確認する。

## ファームウェアと投入ツール

Python 3.9 以上、システムの CA ストア、C++11 対応の g++ があれば、実機や Docker なしでルートから次を実行できる。

```sh
python3 -m compileall -q firmware/tools firmware/scripts tests tools
python3 -m unittest discover -s tests -v
```

API 文書の合成例と C++ の JSON を比較し、正規化結果を統合テストの Python 署名と照合する。値変換、失敗ビット、鮮度、時刻判定、応答期限、設定の検証、NVS 用 CSV、OTA のビルド環境と転送環境の分離、代役を使った OTA ログの抑制も確認する。端末の mbedTLS や実際の NVS 生成器、OTA 転送の試験は含まない。
