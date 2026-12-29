# Changes

## 2.0.1

### Fixed
- **A saved sound could be lost.** 2.0 and earlier said SAVED at once, but wrote only when everything had gone silent: never while SEQ played, and up to about ten seconds late under a long tail. Switching off before that lost the save. Now SAVE writes right away, whatever is playing, and says SAVED only after reading it back. If it could not be written, it says NOT SAVED. Copying and clearing a pattern work the same way.
- The sound drops out for a moment (about 0.1 s) while it saves.

Sounds, presets and saved data are the same as in 2.0.

## 2.0

PRISM 2.0 is the biggest update so far: four new engines, a second LFO, six filters, six more effects, and a sequencer that can play a pattern differently every time round.

**Before you update:** your own presets and patterns are kept, but once 2.0 has saved, 1.3 and older can't read that data any more. Going back, they start from their factory settings.

### New sounds
- **Four engines, twelve in all:** PLUCK (a string), BELL (bells and gongs), BOWED (a bow on a string) and BLOWN (a pipe). Each has its own character on the screen.
- **24 factory presets:** 1–12 are one for each engine, 13–24 show off the effects, the matrix and the filter's envelope.

### Filter
- **Six types:** LP12, LP24, BP, HP, COMB and LADDER. Press `HOME` again for the page, which draws the filter's curve as it moves.
- **An envelope of its own:** press `ENV` again. Until you turn a knob there, it does the same as ENV.

### Modulation
- **A second LFO:** press `LFO` to step through LFO1, its shape, LFO2 and its shape. `SEL` + `LFO` jumps between the two.
- **Eight routes in the matrix**, up from four, with finer amounts (−127 to +127). New destinations: VIBRATO, the LFOs' rates and the effect's knobs.

### Effects
- **Six more, nine in all:** TAPE, CRUSH, PHASER, CHORUS, FLANGER and PAN join DELAY, REVERB and SHIMMER.

### Sequencer and tempo
- **16 patterns**, up from 8. The new ones never play the same way twice.
- **DIR:** forwards, backwards, there and back, random, or a walk.
- **CHANCE, ROTATE, RATCHET, OCTAVE:** press `SEQ` again. Steps that sometimes stay silent, start elsewhere, repeat fast or leap an octave.
- **A tempo that wanders:** press `GLO` three times, and set BY to WALK.
- **Tempo on the ARP page:** hold `SEL` and turn KNOB2.

### Changed
- **SYNC (INT / EXT) has moved** from the SEQ page to `GLO` twice, KNOB2. DIR has taken its place.
- **ARP and SEQ no longer run together:** the one you start last plays.
- The LFO's TARGET is now DEST, with the same list as the matrix. PTCH is called VIBRATO there.

### Fixed
- The first step after `PLAY` was about 20 ms short.

### Your data
Presets and patterns you changed are kept. Presets you never touched become the new factory ones. To keep one of the old sounds, change it a little and save it before you update.

[Cheat sheet](https://github.com/shipbuilding/prism-fm1/blob/main/docs/cheatsheet.pdf) · [Try it in a browser](https://shipbuilding.github.io/prism-fm1/)

---

### 日本語

PRISM 2.0は、これまでで最大の更新です。4つの新しい音源、2つ目のLFO、6種類のフィルター、6つの新しいエフェクターが加わり、シーケンサーは同じパターンを毎回違うように演奏できるようになりました。

**更新の前に：** 自分で作ったプリセットとパターンはそのまま残ります。ただし、2.0で一度保存すると、1.3以前ではそのデータを読めません。1.3以前に戻した場合は、出荷時の設定から始まります。

### 新しい音
- **音源を4つ追加（全部で12）：** PLUCK（はじいた弦）、BELL（鐘や銅鑼）、BOWED（弓で弾く弦）、BLOWN（笛）。それぞれに画面のキャラクターがいます。
- **出荷時のプリセットが24個に：** 1〜12は音源1つに1つずつ、13〜24はエフェクター、マトリックス、フィルターのエンベロープを使った音です。

### フィルター
- **6種類から選択：** LP12、LP24、BP、HP、COMB、LADDER。`HOME`をもう一度押すとページが開き、フィルターのカーブが動く様子も見えます。
- **フィルター専用のエンベロープ：** `ENV`をもう一度押すと開きます。ノブを回すまでは、ENVと同じ動きです。

### モジュレーション
- **2つ目のLFO：** `LFO`を押すたびに、LFO1、その波形、LFO2、その波形と切り替わります。`SEL`＋`LFO`で2つのLFOを行き来できます。
- **マトリックスのルートが4本から8本に：** 量も−127〜+127と細かくなりました。行き先にVIBRATO、LFOの速さ、エフェクターのノブが加わりました。

### エフェクター
- **6つ追加（全部で9）：** DELAY、REVERB、SHIMMERに、TAPE、CRUSH、PHASER、CHORUS、FLANGER、PANが加わりました。

### シーケンサーとテンポ
- **パターンが8つから16に：** 新しい8つは、毎回違って聞こえます。
- **DIR：** 前へ、逆、往復、ランダム、散歩するような進み方から選べます。
- **CHANCE、ROTATE、RATCHET、OCTAVE：** `SEQ`をもう一度押すと開きます。ときどき鳴らない、始まる位置をずらす、連打する、オクターブ跳ぶ、といった変化を付けられます。
- **揺れるテンポ：** `GLO`を3回押し、BYをWALKにします。
- **ARPのページでテンポを変更：** `SEL`を押しながらKNOB2を回します。

### 変更
- **SYNC（INT／EXT）の場所が変わりました。** SEQのページから、`GLO`を2回押したページのKNOB2に移りました。元の場所はDIRになりました。
- **ARPとSEQは同時に動かなくなりました。** あとから始めたほうが鳴ります。
- LFOのTARGETはDESTになり、マトリックスと同じ一覧から選べます。以前のPTCHは、VIBRATOという名前になりました。

### 修正
- `PLAY`の直後の1ステップ目が、約20ミリ秒短くなる不具合を直しました。

### 保存データ
自分で変えたプリセットとパターンはそのまま残ります。出荷時のままのプリセットは新しい音に替わります。前の音を残したいときは、更新の前に少しだけ変えて保存してください。

[チートシート](https://github.com/shipbuilding/prism-fm1/blob/main/docs/cheatsheet_ja.pdf) ・ [ブラウザで試す](https://shipbuilding.github.io/prism-fm1/)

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
