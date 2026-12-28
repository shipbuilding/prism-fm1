# Changes

## 1.3

PRISM 1.3 adds an eighth engine that talks, a pixel character for every engine, and a new set of factory sounds to match.

### New
- **FORMANT, the eighth engine:** a voice made of vowels. KNOB1 (VOWEL) goes through A, E, I, O and U; KNOB2 (SIZE) goes from a big voice to a small one.
- **A character for each engine:** it moves on the screen while nothing sounds. Play a note, or turn KNOB1 or KNOB2, and the waveform takes its place.
- **New factory presets:** one for each engine, in `SELECT`'s order, each made to sound like its character.
- **New start screen:** the eight characters come out of the crystal.

### Fixed
- The `ARP` light stayed on after the arpeggiator was turned off on its own page. It is now lit only while the arpeggiator is on.

### Your data
Patterns, and presets you changed, are kept. Presets you never touched become the new factory ones: the earlier VA bass (3), WAVE lead (6) and VA pad (8) are no longer among them. To keep one, change it a little and save it before you update.

If you go back to 1.2, a preset that uses FORMANT plays as WAVE.

[Cheat sheet](https://github.com/shipbuilding/prism-fm1/blob/main/docs/cheatsheet.pdf) · [Try it in a browser](https://shipbuilding.github.io/prism-fm1/)

---

### 日本語

PRISM 1.3では、しゃべるような8つ目の音源と、音源ごとのドット絵のキャラクターが加わりました。出荷時の音色も、キャラクターに合わせて新しくなっています。

### 追加
- **8つ目の音源FORMANT：** 母音でできた声の音源です。KNOB1（VOWEL）でA、E、I、O、Uと移り、KNOB2（SIZE）で太い声から細い声まで変わります。
- **音源ごとのキャラクター：** 音が鳴っていないあいだ、画面で小さく動きます。鍵盤を弾くか、KNOB1かKNOB2を回すと、波形に切り替わります。
- **新しい出荷時の音色：** 音源1つに1つずつ、`SELECT`の順に、キャラクターに合う音を入れました。
- **新しい起動画面：** 結晶から8つのキャラクターが現れます。

### 修正
- ARPのページでアルペジエーターをオフにしても、`ARP`のランプが点いたままになる不具合を直しました。

### 保存データ
パターンと、自分で変えたプリセットはそのまま残ります。出荷時のままのプリセットは新しい音に替わり、これまでのVAのベース（3番）、WAVEのリード（6番）、VAのパッド（8番）はなくなります。残したい音は、更新の前に少しだけ変えて保存してください。

1.2に戻すと、FORMANTを使ったプリセットはWAVEで鳴ります。

[チートシート](https://github.com/shipbuilding/prism-fm1/blob/main/docs/cheatsheet_ja.pdf) ・ [ブラウザで試す](https://shipbuilding.github.io/prism-fm1/)

## 1.2

PRISM 1.2 adds an effect to every sound, a quicker way to pick chords and patterns, and a new set of factory patterns.

**Before you update:** 1.2 reads what 1.0 and 1.1 saved, but once 1.2 has saved, 1.1 can't read that data any more.

### New
- **Effects:** DELAY (in time with the tempo), REVERB or SHIMMER, one at a time, saved with each preset. Tap `FX` for the page.
- **Hold `FX` and play the keys:** the 16 white keys pick the 16 chords; the black keys pick patterns 1–8 and switch POLY, ARP and LATCH. The screen shows the map.
- **Eight new factory patterns:** a progressive rock suite, mostly in odd meters (7/8, 5/8, 15/16, 13/16, 11/16, 9/16…).
- **Factory presets:** each has an effect chosen for it, and preset 4 (FM bell) is softer, with a lower RATIO and less modulation.

### Changed
- **`FX` no longer switches LINE / MOD.** Press `GLO` twice and turn KNOB1.
- Knobs that pick from a list move one choice per click. The others move faster the faster you turn; hold `SEL` for fine steps.
- Two dots under a tab mean its button has a second page.

### Fixed
- Turning a knob with `SEL` held while recording no longer enters a rest.
- The page buttons no longer change the page behind a dialog.

### Your data
Patterns and presets you changed are kept (your presets start with the effect OFF). Those you never touched become the new factory ones.

[Cheat sheet](https://github.com/shipbuilding/prism-fm1/blob/main/docs/cheatsheet.pdf) · [Try it in a browser](https://shipbuilding.github.io/prism-fm1/)

---

### 日本語

PRISM 1.2では、すべての音色にエフェクトが付き、コードとパターンをすばやく選べるようになりました。出荷時のパターンも新しくなっています。

**更新の前に：** 1.0と1.1の保存データは1.2で読めますが、1.2で一度保存すると、1.1ではそのデータを読めなくなります。

### 追加
- **エフェクター：** DELAY（テンポに同期）、REVERB、SHIMMERから1つを選び、プリセットごとに保存できます。`FX`を短く押すとページが開きます。
- **`FX`を押しながら鍵盤：** 白鍵16個でコード16種、黒鍵でパターン1〜8の選択とPOLY・ARP・LATCHのオン／オフ。割り当ては画面に表示されます。
- **新しい出荷時パターン8つ：** 変拍子を中心にした、プログレッシブ・ロック風の組曲です（7/8、5/8、15/16、13/16、11/16、9/16など）。
- **出荷時の音色：** 8つそれぞれに合うエフェクトを入れました。プリセット4（FMベル）はRATIOと変調を抑え、やわらかい音にしました。

### 変更
- **LINE／MODの切り替えは`FX`ではなくなりました。** `GLO`を2回押し、KNOB1で選びます。
- 一覧から選ぶノブは、1クリックで1つずつ動きます。ほかのノブは速く回すほど大きく動き、`SEL`を押しながら回すと微調整になります。
- タブの下の2つの点は、もう一度押すと2ページ目があるという印です。

### 修正
- 録音中に`SEL`を押しながらノブを回しても、休符が入らなくなりました。
- 確認画面が出ているあいだに、ページのボタンで裏の画面が切り替わらなくなりました。

### 保存データ
自分で変えたパターンとプリセットはそのまま残ります（プリセットのエフェクターはOFF）。出荷時のままだったものは、新しい内容に替わります。

[チートシート](https://github.com/shipbuilding/prism-fm1/blob/main/docs/cheatsheet_ja.pdf) ・ [ブラウザで試す](https://shipbuilding.github.io/prism-fm1/)
