# Reverse Engine v0.1

メーカー: **AMA51** / ソフト名: **Reverse Engine**

入力音声を一定区間ごとに切り取り、区間単位で逆再生するセグメント・リバース
エフェクトです。常時リングバッファへ録音し、区間境界で直近の区間を取り込んで
反転再生します。

## GitHub でビルドする

1. このフォルダの中身を GitHub リポジトリに push します。
2. Actions タブで **Build (AU + VST3)** が自動で走ります
   （手動実行も可: Actions → Build (AU + VST3) → Run workflow）。
3. 完了後、Artifacts の **ReverseEngine-macOS-AU-VST3** から ZIP を
   ダウンロードすると、`Reverse Engine.vst3` と `Reverse Engine.component`
   （AU）が入っています。macOS ランナーで universal binary（arm64 + x86_64）
   としてビルドされます。

JUCE 本体はビルド時に GitHub から自動取得します（FetchContent）。
手元に JUCE を用意する必要はありません。

## ローカルビルド（macOS）

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
cmake --build build --config Release
# 成果物: build/ReverseEngine_artefacts/Release/{VST3,AU}/
```

## パラメータ

| パラメータ | 内容 |
|---|---|
| Size | 区間の長さ 0.0–1.0（Max Size の範囲で換算）。既定 0.5 |
| Size Beats | Note Value モード時の音価 13 択。既定 1/4 |
| Trigger Level | −45〜0 dB。既定 −10 dB |
| Trigger Type | All / Alternating / Random（確率 1/3） |
| Trigger Mode | Milliseconds / Note Value / Trigger on Level。既定 Note Value |
| Max Size | 500 ms / 1 sec / 2 sec。既定 1 sec |
| Time Align | レイテンシ報告のオン/オフ。既定オン |
| Mix | 0–100 %。等パワークロスフェード。既定 100 |
| Stuck | 現在の区間を保持してループ再生。既定オフ |

モード依存: Size と Max Size は Milliseconds / Trigger on Level で有効、
Size Beats は Note Value でのみ有効、Trigger Level は Trigger on Level
でのみ有効です。

## ツールチップ（日本語）

UI の各コントロールに日本語ツールチップが付いています。

- **Size**: 反転する区間の長さです（Milliseconds / Trigger on Level モード時）。Max Size で選んだ範囲の中で変化します。Note Value モードでは Size Beats が優先されます。
- **Size Beats**: Note Value モード時の区間の長さ（音価）です。DAW のテンポに同期します。
- **Trigger Level**: Trigger on Level モードで、入力レベルがこの値（dB）を超えた位置から区間を開始します。他のモードでは無効です。
- **Trigger Type**: 反転の仕方です。All = すべての区間を反転、Alternating = 1区間おきに反転、Random = 確率 1/3 で反転します。
- **Trigger Mode**: 区間長の決め方です。Milliseconds = ミリ秒指定、Note Value = 音価（テンポ同期）、Trigger on Level = 入力レベルを超えた位置から開始します。
- **Max Size**: Size の最大値です（500 ms / 1 sec / 2 sec）。Note Value モードでは無効です。
- **Time Align**: レイテンシをホストへ報告し、他のトラックとタイミングを揃えます。オフにすると報告レイテンシは 0 になります。
- **Mix**: 元の音と反転音のミックス比です。等パワー（コサイン／サイン）でクロスフェードします。
- **Stuck**: 現在の区間を保持して、ループ再生し続けます。新しい区間の取り込みは止まります。

## 実装メモ

- DSP コアは `Source/Engine.h`（JUCE 非依存の単一ヘッダ）で、単体テスト可能です。
  `Tests/test_engine.cpp` が挙動テストです（JUCE 不要）:
  `g++ -std=c++17 -O2 -o test_engine Tests/test_engine.cpp && ./test_engine`
- 信号の流れ: リング記録（4 秒）→ 区間境界ごとに直近 L サンプルを取り込んで反転 →
  次の L サンプルの間、線形補間リーダーで再生（頭・尾 10 ms の線形クロスフェードで
  下地信号と接続）→ 分数ディレイ段 A → 等パワー Mix → 分数ディレイ段 B。
- 区間は隙間なく連続します（All なら出力は常に反転音）。Level モードのみ、L 経過後に
  レベル超過を待ちます。
- 下地信号: Time Align オフ = 入力そのまま / オン = 入力を L サンプル遅らせたもの。
  これにより反転区間が「切り出した元の区間」の真上に重なります。Mix の Dry 側も同じ信号です。
- レベル検波は 二乗 → 1 ポール平滑（100 ms）→ √×√2、閾値は 10^(dB/20)。
- Time Align の報告レイテンシ: ms 系モードでは Max Size（秒）× サンプルレート、
  Note Value モードでは現在の音価長。下地信号が L サンプル分を担当し、2 段の分数ディレイ
  （読み位置平滑 250 ms）が残り（報告値 − L）を半々に埋めます。落ち着いた状態で総遅延は
  報告値に一致します（A/B の配分比は原製品では未解読のため近似）。
- Mix は 2 ms 時定数の 1 ポール平滑で、全チャンネル共通の値を使います。
- Stuck は次の区間境界から効き、新規取り込みを止めて保持区間を繰り返します。
- 区間長が再生中に変わった場合は、読み位置のステップを「取り込み長 ÷ 現在の L」で補正します（近似）。
- 状態保存は JUCE の XML 形式（AudioProcessorValueTreeState）です。
- デモ期限・認証などの販売形態まわりの仕組みは含みません。
