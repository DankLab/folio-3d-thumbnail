# Maintainer: danklab
pkgname=folio-3d-thumbnail
conflicts=(folio-3d-thubnail)
replaces=(folio-3d-thubnail)
pkgver=0.8.7
pkgrel=1
pkgdesc='Unofficial Folio with interactive STL and 3MF previews in column view'
arch=(x86_64)
url='https://github.com/omacom/folio'
license=(MIT)
depends=(folio qt6-base qt6-declarative glib2 libarchive fontconfig wayland zlib)
makedepends=(cmake)
_commit=ade02c9c91021435c20a1cafc5770debaf6e97b7
source=("folio-$pkgver.tar.gz::https://codeload.github.com/omacom/folio/tar.gz/$_commit"
        folio-3d.patch folio-3d.desktop mesh.cpp mesh.h test_mesh.cpp LICENSE)
sha256sums=('fa8a59d8cbdff88848b3ed35a4325f25e24be3a5d75298dfd38e0fe99ec246da'
            'd303600ba0fb246684dd506d99f7cf955afa885684635779445c45928e3724d4'
            'd7f0755ce4a440e5814e7e0c4c934a1b07a1f1877ea359e2383ea0a1cb9dd706'
            'd81f3f3533ce0f227ab44e012a2fca78a6672a2a5a5da5f081407f1571420735'
            '50cb44879d0ad9bfcdc2653c231c70d2d938302f4940b8908488ee5197c5aa2d'
            '3cf75bc9ecdca4d2a5fa344dd475fb61c425924a70002506f8702ccf3030fa80'
            'a2193f5d703cda6ee925782bdb6b6e3bbaed9095638d392178d758b548f59fe6')
options=(!debug !lto)

prepare() {
    cp mesh.cpp mesh.h "folio-$_commit/src/"
    cp test_mesh.cpp "folio-$_commit/tests/"
    patch --fuzz=0 --batch -d "folio-$_commit" -Np1 < folio-3d.patch
}

build() {
    cmake -S "folio-$_commit" -B build -DCMAKE_INSTALL_PREFIX=/usr -DBUILD_TESTING=ON
    cmake --build build --parallel 5 --target folio test_mesh test_ui
}

check() {
    ctest --test-dir build -R '^test_mesh$' --output-on-failure
    QT_QPA_PLATFORM=offscreen build/test_ui folioCheckBoxAndCheckedMenuItemsWorkConsistently columnsPreviewColumnDragSelect
}

package() {
    install -Dm755 build/folio "$pkgdir/usr/bin/folio-3d"
    install -Dm644 folio-3d.desktop "$pkgdir/usr/share/applications/danklab-folio-3d.desktop"
    install -Dm644 LICENSE "$pkgdir/usr/share/licenses/$pkgname/LICENSE"
}
