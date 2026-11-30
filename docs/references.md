# PJ-02 出典と引用範囲

再確認日 2026-12-01。下記は原文の要約。製品資料の画面例と、試験個体で確認した事実は別に記録する。

## 製品仕様・標準

- 共立プロダクツ P18-NTPLR／P18-NTPLRBK製品仕様。SNTP、取得データの到着速度や内部処理に伴う約±2秒のずれ、約±1秒/日の自律精度、40/60 kHzのJJYを記載。±2秒は生じ得るずれの説明。[白モデル](https://prod.kyohritsu.com/P18-NTPLR.html) · [黒モデル](https://prod.kyohritsu.com/P18-NTPLRBK.html)
- 共立のMACアドレス設定資料、手順3・PDF 2ページ目の画面例。LR_Ver1.1、Stack Version v5.31、KBC-P18LAN2、SNTP、秒未満切り捨てと±1秒の説明を確認。ここでの±1秒は画面内の切り捨て説明で、製品ページの到着・処理を含む±2秒と記述の範囲が異なる。型番・版ごとの実装詳細と、試験個体がNTP TX小数部をどう扱うかは未確定。[メーカー設定資料](https://www.kyohritsu.com/recall/img/p18ntplr_mac_address.pdf)
- 共立のリピーター特集のFAQ。正常時約10分、失敗後約20秒間隔で再試行、時刻取得できない間も送信を継続。試験個体の周期は別途ログで測る。[共立FAQ](https://eleshop.jp/shop/e/eP18NTP/)
- 共立の取扱説明書。NTP Serverの設定、起動時の表示、JJY送信機能。設定画面での参照先変更の根拠。[取扱説明書](https://www.kyohritsu.com/eclib/KEISEEDS/MANUAL/p18ntplr.pdf)
- RFC 5905。NTPタイムスタンプ、往復遅延とオフセットの定義。RFC 4330はSNTPの歴史的参照。P18にRFC全体の準拠を仮定しない。[RFC 5905](https://www.rfc-editor.org/rfc/rfc5905.html) · [RFC 4330](https://www.rfc-editor.org/rfc/rfc4330)
- NICTのJJY時刻符号。立ち上がり55%点での秒境界、タイムコードの確認に使用する。[NICT](https://www.nict.go.jp/sts/jjy_signal.html)
- M5StackのATOMS3 Lite資料とWaveshareのLC76G製品情報・回路図。Groveピン、LC76G基板の端子・PPSの確認用。Waveshare Wikiの直接取得は403だった。実物の版・電源条件・RMC/PPS対応は受入時に照合する。[M5Stack](https://docs.m5stack.com/en/core/AtomS3-Lite) · [Waveshare製品仕様](https://www.waveshare.com/product/lc76g-gnss-module.htm) · [回路図](https://files.waveshare.com/wiki/LC76G/manual/LC76G%20GNSS%20Module.pdf)

## 先行事例と類似実装

- 2017-01-28、Toshi.O氏はGPSやテレビから取得した時刻の送出、LAN内の高応答なNTPサーバーを提案。2017-02-01、共立担当者はGPSを使う方式を実験していると返信した。正秒待ち応答の実測値は当該コメントにない。[共立ブログのコメント](https://kyohritsu.livedoor.blog/archives/49268589.html#comments)
- 2018-07-20、AndCycle氏は黒モデルで電波時計を校時したとき約1〜2秒の誤差を報告。測定基準や不確かさの説明がない個人報告として引用する。[PTT](https://www.ptt.cc/bbs/watch/M.1532041784.A.35F.html)
- 2017-06-23、黒モデルの参照先をpool.ntp.orgから国内MFEEDに変更した記録。変更前後の定量比較は記載されていない。[あたごやまにっき](https://kadono.xsrv.jp/2017/06/23/3560)
- 2014-06-13、Microchip製ライブラリを扱った個人記事の掲載コードでは、TX小数部が0.5秒以上で整数秒を繰り上げる。記事は小数部保持と遅延補正等を加えるクライアント側の改造例。P18資料の画面にある切り捨て説明とは挙動の記述が異なる。旧Microchip 5.42.08資料は別版の文書ミラーとして参照し、v5.31の表示例やP18実機の内部コードへの帰属は保留する。[SNTP.cの改造](https://days-of-programming.blogspot.com/2014/06/sntpc.html) · [Microchip 5.42.08資料ミラー](https://documentation.help/Microchip-TCP.IP-Stack/SNTP.html)
- ESP32でGPS/PPSを時刻源とする公開例あり。dniminennの実装はW5500を使いパケット時刻付けを改善する。公開コードの記述から、今回の登録済みP18に対し正秒まで待って応答する方式との違いを説明できる。[ESP32 NTP実装](https://github.com/dniminenn/esp32-ntp)
- 今回はP18-NTPLR、正秒、NTP応答、GPS、ESP32、second alignedなどの語で検索した範囲で、同じ方式によりP18のJJY出力をA/B評価した報告を確認できなかった。公開稿ではこの探索範囲を示す。

## 公開手続き

- [GitHubの機微情報削除ガイド](https://docs.github.com/en/authentication/keeping-your-account-and-data-secure/removing-sensitive-data-from-a-repository)
- [Qiitaの登録ページ](https://qiita.com/signup)
- [ZenodoのGitHubリリース保存手順](https://help.zenodo.org/docs/github/archive-software/github-upload/) · [引用メタデータ](https://help.zenodo.org/docs/github/describe-software/)
