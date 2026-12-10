# Third-party notices

DataRecall uses the dependencies listed below. Version numbers for a particular release candidate are recorded in BUILD-INFO.json. Linux uses Debian-managed runtime libraries. The Windows archive includes the matching OpenSSL runtime DLLs, with other libraries supplied by Windows or linked through vcpkg.

| Dependency | Version or source | License |
| --- | --- | --- |
| cpp-httplib | 0.70.0 pinned by SHA-256 in CI | MIT |
| JSON for Modern C++ | 3.11.3 on Debian 13, vcpkg version recorded for Windows | MIT |
| OpenSSL | 3.x including system packages on Linux and the runner's matching runtime on Windows | Apache License 2.0 |
| SQLite | 3.37 or later, system package or vcpkg | Public domain declaration, including the SQLite amalgamation |
| libpng | Debian 13 libpng16, Linux decoder | libpng licenses as recorded in its Debian copyright file |
| libjpeg-turbo | Debian 13 libjpeg62-turbo, Linux decoder | IJG, modified BSD, and zlib terms as recorded in its Debian copyright file |
| Windows Imaging Component | Windows operating system component | Microsoft Windows terms |
| Visual C++ x64 runtime | Microsoft redistributable required on Windows when absent | Microsoft redistributable terms |

Full notices for the bundled or compiled-in MIT and Apache dependencies are under licenses/ in the release archive and packaging/licenses/ in source. Linux dependency copyright files are installed through the distribution package manager. SQLite publishes its [public-domain statement](https://www.sqlite.org/copyright.html). Playwright and Chromium are development/test tools and are supplied separately through their official distributions.

The dependency notices do not grant a license for the DataRecall project itself.
