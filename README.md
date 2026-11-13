# ShadowFairy 3D

2体の妖精猫を同時にあやつり、2体の間を往復するリングで敵をたおす、小さな3Dアクション。
C++17 と DirectX11 だけで作ってあります（外部ライブラリは DirectXMath と XAudio2 のみ）。

## 遊ぶ

フォルダの中の **`遊ぶ.bat`** をダブルクリックします（音を出したくないときは **`遊ぶ（音なし）.bat`**）。
実行ファイルがまだ無いときは、自動でビルドしてから起動します。
ボスだけ練習したいときは **`ボスと戦う.bat`**（5つのステージを飛ばして、強化なしでボス戦から始まります）。

| 操作 | キーボード | PS5 コントローラー |
|---|---|---|
| 1P（黒猫）の移動・弾 | W A S D ・ 左 Shift | 左スティック ・ L1 か L2 |
| 2P（白猫）の移動・弾 | 矢印キー ・ 右 Shift | 右スティック ・ R1 か R2 |
| あそぶ・決定・もう一度 | Enter（もう一度は R でも） | × |
| チュートリアル（タイトルで） | T | △ |
| タイトルへ戻る（タイトルでは終了） | Esc | OPTIONS（終了はキーボードの Esc） |
| 強化を選ぶ | A ／ D か ← ／ → で選んで、Enter で決定 | 十字キーかスティックの左右で選んで、× で決定 |

- 移動は「画面基準」です。カメラは、黒猫が左・白猫が右に見えるように回り込みますが、上に倒せばいつも画面の上へ進みます。
- PS5 コントローラーは USB でも Bluetooth でも使えます。つないであれば、そのまま使えます。
- 弾は、いちばん近い敵へ自動で飛びます（どの角度へも飛ぶ）。猫の足元の輪が「体のある場所」、三角が「弾の飛ぶ向き」です。
- ステージの合間に出る強化は 6 種類（最大HP・移動・リング速度・リング拡大・雷・衝撃波）で、毎回そのうちの 3 つが出ます。
  雷と衝撃波は、取ると自動で攻撃してくれます。

## ボス戦（ステージ 5 の後）

5つのステージを終えると、最後に **おおネズミ王** が落ちてきます。MMORPG のボス戦をまねた作りです。

- 攻撃は決まった順番で出ます。画面の上に、今ためている攻撃の名前と進み具合（詠唱バー）が出ます。
- どの攻撃にも予備動作があり、地面に予告（赤い形）が出ます。予告が埋まりきった瞬間に攻撃が出るので、その前に外へ出ます。
- HP が 66%・33% まで減ると **ため咆哮** が来ます。2体でボスをはさんで **リングを 4 回当てる** と止められて、ボスがしばらく動けなくなります。
  止められないと、どこにいても大きなダメージを受けます。その後は攻撃の種類が増えて、予備動作も短くなります。
- ボス戦で倒れても、ステージ 1 には戻りません。強化を持ったまま、ボス戦の最初からやり直せます。

| 攻撃 | 予備動作 | 危ない所 → よけ方 |
|---|---|---|
| ねずみパンチ | 腕を頭の後ろまで振りかぶる | 猫の足元の円 → 円の外へ（後半は2体とも狙われる） |
| かみつき | 頭を後ろへ引いてのけぞる | 正面の扇形 → 横か後ろへ |
| しっぽなぎ払い | 尻尾を片側へ巻き込む | 後ろ側の広い扇形 → 正面へ |
| 右うで・左うでなぎ払い | 片方の腕を高く上げる | 上げた腕の側ぜんぶ → 反対側へ |
| のしかかり | しゃがんでから高く跳ぶ | 舞台の真ん中の大きな円 → 左右の端へ |
| 大声の輪 | 胸をふくらませてのけぞる | ボスから離れた所ぜんぶ → ボスの近くへ |
| とっしん | 前のめりになって足ぶみ | ボスから伸びる太い直線 → 線の外へ |
| チーズの雨 | 両腕を上げて投げる | 次々に落ちる円（3個に1個は猫を狙う） → 止まらず動き続ける |
| あつまれの術 | 両腕を前に出して目が光る | 片方の猫に付いた金色の円 → **2体とも同じ円に入る** |
| ちらばれの術 | 同上 | 2体それぞれに付いた赤紫の円 → **円が重ならないよう離れる** |
| 色あわせの術 | 同上 | 紫と水色の円 → **黒猫は紫、白猫は水色に入る**（相手のいる辺りに出るので、場所を入れ替える） |
| ため咆哮 | 息を吸ってふくらんでいく | 舞台ぜんぶ → **リングを 4 回当てて止める** |

## ビルドする（PowerShell）

```powershell
.\build.ps1            # Debug（D3D11 デバッグレイヤー付き）
.\build.ps1 Release    # Release（遊ぶ・速さを測るとき）
```

## Visual Studio で開く

**`ShadowFairy3D.slnx`** をダブルクリックします。上のボタンが `Debug` / `x64` になっているのを確かめて、
「ビルド → ソリューションのビルド」（Ctrl + Shift + B）、「デバッグ → デバッグの開始」（F5）で遊べます。
F5 で起動すると音が鳴ります。

ファイルを足したり消したりしたら、次を実行して Visual Studio 側の一覧を作り直します（Visual Studio は閉じておく）。

```powershell
python tools\update_project.py
```

## 確かめる（ウィンドウを出さない）

```powershell
.\shot.ps1 title                    # タイトル画面を captures\title.png に保存
.\shot.ps1 game -Time 12            # 自動操縦で 12 秒遊ばせた画面
.\shot.ps1 tutorial -Time 20        # 自動操縦で 20 秒進めたチュートリアル
.\shot.ps1 game -View normal        # 途中の情報を表示（albedo / normal / roughness / ao / shadow / metallic）
.\shot.ps1 game_powers -Time 8      # 雷・衝撃波・リング拡大を最初から持たせた画面
.\shot.ps1 game_boss -Time 18.4     # ボス戦を自動操縦で 18.4 秒進めた所（HP が減らない設定で撮る）

.\bin\Release\ShadowFairy3D.exe --benchmark 600 --time 20    # 1フレームの時間を測る（60fps の予算は 16667 us）
.\bin\Debug\ShadowFairy3D.exe --smoke 1500                   # 見えないウィンドウで タイトル → チュートリアル → 本番 を通す
.\bin\Debug\ShadowFairy3D.exe --dump-audio captures\audio    # 効果音と BGM を wav に書き出す（鳴らさない）
.\bin\Debug\ShadowFairy3D.exe --pad-test 5                    # PS5 コントローラーから届いたデータを 5 秒間ログに出す
python tools\check_audio.py captures\audio                    # 書き出した wav を数値で検査する
```

爆発・雷・衝撃波のような一瞬の演出は、撮影のログに起きた時刻（`[capture] lightning at 7.43 sec` など）が出るので、
その少し後の時刻を `-Time` に指定すると撮れます。

撮影できる画面：`title` `tutorial` `game` `game_close` `game_powers` `game_boss` `game_boss_over` `game_boss_retry` `game_upgrade` `game_over` `arena` `arena_low` `materials` `floorA` `floorB` `wallA` `wallB`

## モデルを作り直す

```powershell
& "C:\Program Files\Blender Foundation\Blender 5.3\blender.exe" -b -P tools\blender\make_models.py   # 猫・スライム・舞台
& "C:\Program Files\Blender Foundation\Blender 5.3\blender.exe" -b -P tools\blender\make_rat.py      # ボスのネズミとチーズ
```

## 文字の画像を作り直す

タイトルや「Good !」「STAGE」「SCORE」などの英字と数字は、[Cool Text](https://ja.cooltext.com/) の「Fantasy」スタイルで作った画像。
日本語の説明文だけは、Cool Text の書体に日本語が無いので、パソコンに入っている書体で描いている。

1. Cool Text で文字を作り、PNG を `assets/text_source/` に保存する（ファイル名は今あるものに合わせる）
2. ゲームで読める形（`.sft`）に変換する

```powershell
python tools\convert_text_images.py
```

`digits.png`（`0123456789/` を1枚に並べたもの）は、変換のときに1文字ずつに切り分けられる。

## フォルダ

| 場所 | 中身 |
|---|---|
| `src/game` | ゲームのルール（描画・音・キーボードを知らない） |
| `src/scene` | ルールの状態を、描くものと画面の表示に直す |
| `src/render` | 描画（影・G バッファ・ライティング・ブルームなど） |
| `src/audio` | 効果音と BGM を計算で作って XAudio2 で鳴らす |
| `src/core` | 起動・ウィンドウ・キーボード・撮影モード |
| `shaders` | HLSL（起動時に読み込む。模様と空もここで計算して焼き込む） |
| `assets/models` | Blender で作ったモデル（独自の `.sfm` 形式）。`rat_*.sfm` と `cheese.sfm` はボス用 |
| `assets/text_source` | Cool Text で作った文字の画像（PNG。元データ） |
| `assets/text` | 上を変換したもの（独自の `.sft` 形式。ゲームが読むのはこちら） |
| `tools` | モデルを作るスクリプト、文字の画像の変換、音の検査、計測 |
