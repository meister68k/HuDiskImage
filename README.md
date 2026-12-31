# HuDiskImage - Human68kディスクイメージ操作ツール -

2026-12-14 by Meister

## 概要

HuDiskImageは、X68000のフロッピーディスクイメージやHDDイメージ内のファイルを、コマンドラインから一覧・追加・取出し・削除するツールです。PC-9801の対応HDDイメージも操作できます。

Linux(おそらく他のUNIX like OSも)とWin32コンソールに対応しています。

### ライセンスについて

本プログラムのコード及びドキュメントには、他者のコードやドキュメントを含んでいません。
This program is marked CC0 1.0 Universal. To view a copy of this mark, visit https://creativecommons.org/publicdomain/zero/1.0/
このプログラムは、クリエイティブ・コモンズ CC0 1.0 Universal によるパブリックドメイン提供に準拠しています。

### 実装者について

本プログラムの実装はそのほとんどをAIエージェントに任せています。
ドキュメントも次節以降はAIエージェントによるものです。
もちろんAIエージェントの使用に関わらずCC0宣言によっても免責されない範囲の責任はAIへの指示者(オリジナル版においては私Meister)に帰するものです。

## 対応イメージ

- X68000標準2HD 1.2MBのXDFフロッピーディスクイメージ
- Human68kパーティションテーブルを持つSASI HDDイメージ（最大40MB）
- NHD形式のPC-9801 HDDイメージ

HDDイメージではFAT16パーティションを操作します。PC-98はNHD形式のみ対応しています。

## ビルド

ホスト環境にはC++20対応のg++とGNU Makeが必要です。

```sh
make host
# または: make all
```

実行ファイルは `build/host/HuDiskImage` に生成されます。

Windows版はMinGW-w64クロスコンパイラを使ってビルドできます。

```sh
make win64  # x86_64-w64-mingw32ucrt-g++
make win32  # i686-w64-mingw32-g++
```

生成先はそれぞれ `build/win64/HuDiskImage.exe`、`build/win32/HuDiskImage.exe` です。`make release` は3環境の実行ファイルをZIP／tar.gzにまとめ、ソースアーカイブを別に作成します。必要なクロスコンパイラ、`tar`、`zip`、`sha256sum` を用意してください。

## 使い方

```text
HuDiskImage [OPTIONS] IMAGE [OPTIONS] COMMAND [ARGS...]
```

オプションはイメージファイル名の前後どちらにも置けますが、コマンド名より前に指定してください。
`--version` はイメージ名やコマンドを付けず、単独で実行します。

### コマンド

| コマンド | 使い方 | 説明 |
|---|---|---|
| `ls` | `IMAGE ls [DIR]` | ディレクトリの内容を表示 |
| `put` | `IMAGE put FILE [IMAGE_PATH]` | ホストのファイルをイメージへ追加・上書き |
| `get` | `IMAGE get PATH [DEST]` | イメージ内のファイルをホストへ取出し |
| `cat` | `IMAGE cat PATH...` | ファイルの内容を標準出力へ表示 |
| `mkdir` | `IMAGE mkdir DIR...` | ディレクトリを作成 |
| `rmdir` | `IMAGE rmdir DIR...` | 空のディレクトリを削除 |
| `rm` | `IMAGE rm PATH...` | ファイルを削除 |
| `format` | `HDD_IMAGE format` | 選択パーティションをFAT16で初期化（内容を消去） |
| `xdf2hdf` | `HDD_IMAGE xdf2hdf XDF_IMAGE` | XDF内のファイルとディレクトリを既存HDDへ追加 |
| `mbr` | `IMAGE mbr IPL_FILE` | 先頭1024バイトへIPLを書き込む（XDF／SASI HDD） |
| `partipl` | `HDD_IMAGE partipl IPL_FILE [--bpb]` | パーティション先頭1024バイトへIPLを書き込む（.HDFのみ） |
| `_b_read` | `IMAGE _b_read START [LENGTH]` | 指定セクタをバイナリで標準出力へ出力（デバッグ用） |

### オプション

| オプション | 説明 |
|---|---|
| `--msdos` | MS-DOS互換の8.3ファイル名として扱う |
| `--pc98` | PC-98 NHDイメージとして明示的に扱う。8.3ファイル名を使用 |
| `--partition N` | HDD内のパーティションを選択。省略時は第1パーティション |
| `--version` | バージョンを表示 |
| `--help` | ヘルプを表示。引数なしでも表示 |

`.NHD`拡張子（大文字・小文字は区別しません）のイメージはNHDとして自動判別します。その他のベタイメージは内容と容量からFDまたはX68000 HDDとして判定します。

`_b_read`のセクタ長は、XDFが1024バイト、SASI HDDが256バイト、PC-98 NHDがデータ領域の512バイトです。セクタ番号と長さは0x付き16進数で指定できます。

### 使用例

```sh
# XDFフロッピーの一覧とファイル追加
HuDiskImage system.xdf ls
HuDiskImage system.xdf put README.TXT

# SASI HDDの第1パーティションを操作（番号省略時は1）
HuDiskImage system.hdf ls
HuDiskImage system.hdf --partition 2 ls

# XDF内のファイル一式を既存HDDの第1パーティションへ追加
HuDiskImage system.hdf xdf2hdf additional.xdf
HuDiskImage system.nhd xdf2hdf additional.xdf

# パーティション1をFAT16で初期化（既存内容は消去）
HuDiskImage system.hdf format

# 先頭1024バイトへIPLを書き込む（IPLファイルは1024バイトちょうど）
HuDiskImage system.hdf mbr ipl.bin
HuDiskImage system.xdf mbr ipl.bin

# パーティション先頭へIPLを書き込む（.HDFのみ、--bpbで全セクタ数と開始セクタを設定）
HuDiskImage system.hdf partipl ipl.bin
HuDiskImage --partition 2 system.hdf partipl ipl.bin --bpb

# 指定セクタをバイナリで出力（リダイレクト／パイプ）
HuDiskImage system.hdf _b_read 0x12ef > sector.bin
HuDiskImage system.xdf _b_read 0 2 | od -Ax -tx1z

# PC-98 NHDイメージを操作
HuDiskImage system.nhd ls
HuDiskImage --pc98 system.nhd put README.TXT

# ファイルの取出しと削除
HuDiskImage system.xdf get README.TXT
HuDiskImage system.xdf rm README.TXT

# バージョン表示
HuDiskImage --version
```

Human68kモードでは18.3ファイル名を使用します。`--msdos` または `--pc98` を指定した場合は8.3ファイル名を使用します。

## 注意と制限

- 書込み系コマンドはイメージファイルを直接変更します。操作前にバックアップを作成してください。
- X68000 HDDとPC-98 HDDでは、それぞれ選択した1つのFAT16パーティションを操作します。
- FAT32、VFAT長いファイル名、ディスクの修復には対応していません。`format`はX68000 SASI HDDパーティションの初期化に対応します。
- `mbr`はXDFとX68000 SASI HDDのみに対応し、PC-98 NHDは対象外です。先頭1024バイトを上書きするため、操作前にバックアップを作成してください。
- `partipl`は`.HDF`のみに対応し、`.XDF`と`.NHD`は対象外です。IPLは1024バイトちょうどで、選択パーティションの先頭1024バイトを上書きします。
- 同じイメージを複数のプロセスから同時に操作しないでください。

詳細な形式・動作仕様は[HuDiskImage_spec.md](HuDiskImage_spec.md)を参照してください。
