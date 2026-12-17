# TimeTrace Desktop · third-party notices

TimeTrace code is distributed under the MIT license in `LICENSE`. The source and build instructions are in the [TimeTrace repository](https://github.com/OVoTATQAQ/TimeTrace). The named libraries retain their own licenses.

## Qt 6.8.3

This application uses the unmodified open-source Qt Base libraries from The Qt Company Ltd. and Qt contributors under the GNU Lesser General Public License version 3. It dynamically links Qt Core, GUI and Widgets, uses Qt Concurrent, and loads the Windows platform plugin. The license texts are `licenses/LGPL-3.0-only.txt` and `licenses/GPL-3.0-only.txt`. The upstream component inventory, including copyright and license references, is in `licenses/qtbase-6.8.3.spdx`. See also the [Qt 6.8 third-party notices](https://doc.qt.io/qt-6.8/licenses-used-in-qt.html).

The matching source, including build scripts and third-party notices, is offered in **TimeTrace-QtBase-source-6.8.3** alongside the Windows download in the same Actions run. The unmodified upstream archive is also available [from Qt](https://download.qt.io/archive/qt/6.8/6.8.3/submodules/qtbase-everywhere-src-6.8.3.tar.xz). Its SHA-256 is `56001b905601bb9023d399f3ba780d7fa940f3e4861e496a7c490331f49e0b80`.

You may replace the shared libraries and the matching plugin with compatible modified builds. You may modify the application for your own use and reverse engineer it to debug modifications to the libraries. Close the application before replacing DLLs, keep the architecture and compiler ABI compatible and retain the same relative paths. No signature or integrity restriction blocks a modified library. If redistributing the binaries, provide the corresponding source and license notices.

## Other components

- [SQLite 3.55.0](https://sqlite.org/copyright.html) is in the public domain. The application uses the amalgamation, compiled without extension loading.
- [nlohmann/json 3.12.0](https://github.com/nlohmann/json/releases/tag/v3.12.0) is MIT-licensed. See `licenses/LICENSE.nlohmann-json.txt`.
- The portable MinGW build includes the GCC 13.1 runtime libraries under GPLv3 with the [GCC Runtime Library Exception](https://gcc.gnu.org/onlinedocs/libstdc++/manual/license.html). See `licenses/GPL-3.0-only.txt` and `licenses/GCC-Runtime-Library-Exception.txt`.
- MinGW-w64 and winpthreads notices are included in `licenses/COPYING.MinGW-w64-runtime.txt` and `licenses/winpthreads.txt`.
