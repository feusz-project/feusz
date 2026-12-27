# Veusz 引き継ぎアイコンと `Add implicit` アイコンに関する意見

作成日: 2026-12-27（対象リビジョン: `d28f7a1`）  
確認方法: `src/app/icons/` の SVG ソースおよび `src/app/icons.cpp` / `src/app/settingicons.cpp` の描画処理を確認し、ライト背景（`#eff0f1`）と Breeze Dark 背景（`#2a2e32`）の両方で 16px / 24px / 40px にレンダリングして目視確認した。

直前の `d36eb06` でメニューとツールバーのアイコンが `feusz-*` の単色ライン（`currentColor`）に刷新された今、残っている Veusz 引き継ぎアイコン（`button_*`, `settings_*`, `veusz-eye*`, `veusz-dropdown*` 等）と `button_implicit.svg` についての見解をまとめる。

---

## 1. 何を指しているかが分かりやすいか？

**結論：Veusz 既知のユーザーには通じるものが多い一方、初見・16px 表示では識別しづらいものが目立つ。特に `Add implicit`（`src/app/icons/button_implicit.svg`）はモチーフ選びに課題がある。**

- **`Add implicit`（`button_implicit.svg`）の問題点**
  - 現状は「L 字軸の中に、**薄緑（`#b8ecc0`）で塗りつぶされた傾いた楕円**」。
  - `button_function.svg`（曲線の下を薄緑で塗った山型）に色を合わせた意図は分かるが、**陰関数 $F(x, y)=0$ は「線（零等高線）」であって面（塗りつぶし）ではない**（`implicit` ウィジェット自体も `Line` のみで塗りを持たない）。
  - 中を塗った楕円になっているせいで、16px では **「楕円図形（`ellipse`）」「共分散楕円（`button_covariance`）」「画像（`button_image` の紫の傾いた楕円）」とシルエットが酷似**し、初見で陰関数とはまず判別できない。
  - **改善案：** 塗りをやめ、**線だけ**で「$y=f(x)$ では書けない多価曲線」（8 の字／レムニスケート、あるいは閉ループ＋離れた枝など）を描けば、一目で陰関数だと伝わる。
- **Veusz 引き継ぎアイコンで分かりにくい／紛らわしいもの**
  - **`button_nonorthpoint`**：極座標・三角座標用の点プロットなのに**直交 L 字軸＋オレンジ点**になっており、通常の `xy` と紛らわしい。
  - **`button_xy`**：オレンジの 4 芒星 3 つ。Veusz 経験者には記号として通じるが、初見では「散布図・折れ線」より「星・キラキラ」に見える（新設の `feusz-xy.svg` の方がずっと直感的）。
  - **`button_function3d`**：3D 軸上のオレンジ同心円（目玉焼き・的のよう）で曲面関数に見えにくい（隣の `button_surface3d` の方が明確）。
  - **`button_vectorfield`**：16px では矢じりが潰れて「赤い破線の縞」に見える。
  - **`button_svgfile`**：ジグザグ線＋鉛筆で「編集／お絵描き」に見え、SVG ファイルと分かりにくい。
  - **`settings_main`（紫の下向き三角）** と **`settings_stylesheet`（`|→|`）**：記号の意味が初見では全く分からない。
  - **`button_binding`（Feusz 追加）**：概念表現は丁寧だが、16px に対して要素（左枠＋線 3 本＋色箱 3 個＋白フチ）が多すぎてやや過密。
- **比較的分かりやすいもの：** `button_bar`, `button_histo`, `button_boxplot`, `button_colorbar`, `button_polar`, `button_ternary`, `button_surface3d`, `button_volume3d`, `button_page`, `button_document`, `button_key`, `button_label` はモチーフ自体が明快。

---

## 2. 色彩やデザインに統一感はあるか？

**結論：統一感はない。**「Veusz 資産内部の不統一」と「新しい `feusz-*` アイコンとの断絶」の二重の不統一がある。

1. **Veusz 引き継ぎアイコン内部の不統一**
   - パステル塗り＋黒枠（`bar`, `histo`, `function`）、原色の太線（赤の `ellipse`・青の `line`/`covariance`・深緑の `rect`・黄緑の `polygon`）、ぼかしグラデーション（`image`）、絵本調クリップアート（`imagefile` の木、`svgfile` の鉛筆）、無彩色線画（`graph`, `axis`, `grid`）が、共通のカラーパレットも線幅ルールもなく混在している。
   - `settings_*.svg` はさらに顕著で、**不透明な白四角背景**（`settings_axisline`, `settings_axismajorticks`, `settings_axisgridlines` 等）、**白フチ取り**（`settings_border`, `settings_plotline` 等）、**透過フチなし**（`settings_contourfill`）が混在し、しかも `settings_lighting.svg` 等は `viewBox` 定義がなく描画が枠からはみ出す（Qt の SVG レンダラでサイズ解釈が崩れる）状態のものまで混ざっている。
2. **`feusz-*`（新アイコン）との画風の断絶**
   - `d36eb06` でツールバー・メニューがすべて「均質な線幅・単色フラット」の現代的な `feusz-*` に揃った結果、**Insert メニュー配下・Editing ツリーの `button_*`、Formatting タブの `settings_*`、Properties の `veusz-eye*` だけが 2000 年代 Inkscape 調のまま強く浮いて見える**ようになっている。
   - `button_implicit.svg` は Veusz の `button_function.svg` に合わせたため、Veusz 群には馴染む一方で、Feusz 全体が向かっている新しいデザイン言語とは逆方向になってしまっている。

---

## 3. ダークモードにおいてベストな見やすさになっているか？無理な対応になっていないか？

**結論：ベストとは言えず、明確に「無理な応急処置」になっている。**

`src/app/icons.cpp` では `feusz-*` のみ `LineIcon` で `currentColor` をパレット文字色へ動的置換しており、`button_*` / `settings_*` / `veusz-*` は **固定色 SVG のまま** 描画される。その結果、ダーク背景（`#2a2e32` 等）で次の無理が生じている。

1. **「白フチ取り（ホワイトハロー）」による中抜き・シール化（最大の無理）**
   - Veusz はダークテーマ対策として「細い黒線（0.5〜1px）の下に太い白線（1.5〜2.6px）を敷く」手法を取っており、`button_implicit.svg` や `button_binding.svg` もこれを踏襲している。
   - ダーク背景では、**本来くっきりした 1 本線であるはずの軸・枠・曲線が「黒い芯の入った太い白い中抜きチューブ／切り抜きステッカー」**に見えてしまう（特に `button_axis`, `button_axis3d`, `button_graph`, `button_graph3d`, `button_grid`, `button_scene3d`, `button_ellipse`, `button_implicit`, `settings_border`, `settings_plotline`, `settings_gridline`）。16px では線が二重に見えて解像感が落ち、スタイリッシュさも大きく損なわれる。
2. **不透明な白い四角パッチの張り付き**
   - `settings_axisline`, `settings_axismajorticks`, `settings_axisminorticks`, `settings_axisgridlines`, `settings_axisminorgridlines`, `settings_plotfillabove`, `settings_plotfillbelow` などは白い塗り背景を持っており、ダークモードのタブ上で**白い紙片がべったり貼られた見た目**になる。
   - また `src/app/settingicons.cpp` で動的生成している `LineStyle` / `Marker` / `Arrow` / `FillStyle` / `FillStyleExtended` も `pix.fill(Qt::white)` 固定のため、ダークモードのドロップダウン内に白い四角が並ぶ。
3. **表示／非表示や無効状態の差が分かりにくい**
   - `veusz-eye` と `veusz-eye-grey` はどちらも太い白フチがあるため、ダーク背景では目の色の違いより白フチが目立ち、表示・非表示の差が弱くなる。
   - `FormattingTabs` で非表示タブを `QIcon::Disabled` にしても、白フチや白背景が強く残るため視覚的にすっきりしない。
4. **白フチすら無い黒線アイコンの埋没（潜在）**
   - リソースに同梱されている `error_*.svg` 群（現状 `settingIcon` には未接続）は白フチなしの純黒（`#000000`）で、ダーク背景（`#2a2e32`）上ではほぼ見えない（コントラスト比約 1.3:1）。

---

## おすすめの方向性

- **最小の修正（今すぐ効く）:**
  - `button_implicit.svg` を「薄緑の塗りつぶし楕円」から **塗りなしの多価曲線（8 の字やループ＋枝）** に差し替える。
- **本質的な解決（無理な白フチからの脱却）:**
  - `d36eb06` の `LineIcon` 方式はダークモード対応として極めて自然で美しいので、**`button_*` / `settings_*` / `veusz-eye*` / `veusz-dropdown*` も同じテーマ追従 SVG へ段階的に置き換える**のがベスト。
  - その際、プロット種別アイコン（`button_*`）まで完全単色にすると見分けにくくなる場合は、**「軸・枠・主線は `currentColor`（ライト＝濃灰／ダーク＝白）、データ要素だけアクセント色 1〜2 色（白フチなし、ライト／ダークで明度調整）」の 2 トーン `LineIcon`** に拡張すると、**分かりやすさ・統一感・ダークモードの美しさ**の 3 つを無理なく両立できる。
  - あわせて `settingicons.cpp` の動的アイコンも `pix.fill(Qt::white)` をやめ、透過背景＋`QPalette::WindowText` で描画（テーマ切替時にキャッシュ破棄）すると、ダークモード全体の一体感が一段上がる。
