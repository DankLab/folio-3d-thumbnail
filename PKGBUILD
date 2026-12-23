# Maintainer: danklab
pkgname=folio-3d-thumbnail
conflicts=(folio-3d-thubnail)
replaces=(folio-3d-thubnail)
pkgver=0.8.7
pkgrel=2
pkgdesc='Unofficial Folio with interactive STL and 3MF previews in column view'
arch=(x86_64)
url='https://github.com/omacom/folio'
license=(MIT)
depends=(folio qt6-base qt6-declarative glib2 libarchive libseccomp fontconfig wayland zlib)
makedepends=(cmake)
_commit=ade02c9c91021435c20a1cafc5770debaf6e97b7
source=("folio-$pkgver.tar.gz::https://codeload.github.com/omacom/folio/tar.gz/$_commit"
        folio-3d.patch folio-3d.desktop mesh.cpp mesh.h test_mesh.cpp LICENSE geometry.h reader.cpp)
sha256sums=('fa8a59d8cbdff88848b3ed35a4325f25e24be3a5d75298dfd38e0fe99ec246da'
            '07dbd9ca61ef4deae6c12eb82793b62b1b13869bf9b55d98378c0818554c7108'
            'd7f0755ce4a440e5814e7e0c4c934a1b07a1f1877ea359e2383ea0a1cb9dd706'
            'd968c7da9c255836e4175341c4e5be6d0c5817e5a5eb84bad241cef5a5703a03'
            '0d90510415c2326035daddbb45440191d0303506faa411fe14297cc5f7f70d8b'
            '90f75a8087613c3194b4dae4a0a2cc9e88895fc895e3965b909e96734fc23932'
            'a2193f5d703cda6ee925782bdb6b6e3bbaed9095638d392178d758b548f59fe6'
            '088ee0a98916104f9b2ee44483f649a8cfe0c9a7365d71d68cbd7b25753d9901'
            '8a5562b80b08f09c5d84a77abbc986d77c8380b725457181c4c715ed63a542cf')
options=(!debug !lto)

prepare() {
    cp reader.cpp "folio-$_commit/"
    cp geometry.h mesh.cpp mesh.h "folio-$_commit/src/"
    cp test_mesh.cpp "folio-$_commit/tests/"
    patch --fuzz=0 --batch -d "folio-$_commit" -Np1 < folio-3d.patch
}

build() {
    cmake -S "folio-$_commit" -B build -DCMAKE_INSTALL_PREFIX=/usr -DBUILD_TESTING=ON
    cmake --build build --parallel 5 --target folio test_mesh test_ui
}

check() {
    unset FOLIO_TEST_INVALID_READER
    ctest --test-dir build -R '^test_mesh$' --output-on-failure
    # Exercise fail-closed paths without modifying the real worker.
    local isolated
    isolated=$(mktemp -d "$srcdir/build/rejection.XXXXXX")
    cp build/test_mesh "$isolated/"
    (
        export QT_QPA_PLATFORM=offscreen FOLIO_TEST_INVALID_READER=1
        "$isolated/test_mesh" isolatedReader || exit 1
        # A complete triangle of out-of-range floats (0xffffffff is NaN).
        printf '%s\n' '#!/bin/bash' 'printf "\377%.0s" {1..36}' > "$isolated/folio-3d-reader"
        chmod +x "$isolated/folio-3d-reader"
        "$isolated/test_mesh" isolatedReader || exit 1
    )
    QT_QPA_PLATFORM=offscreen build/test_ui folioCheckBoxAndCheckedMenuItemsWorkConsistently columnsPreviewColumnDragSelect
}

package() {
    install -Dm755 build/folio-3d-reader "$pkgdir/usr/bin/folio-3d-reader"
    install -Dm755 build/folio "$pkgdir/usr/bin/folio-3d"
    install -Dm644 folio-3d.desktop "$pkgdir/usr/share/applications/danklab-folio-3d.desktop"
    install -Dm644 LICENSE "$pkgdir/usr/share/licenses/$pkgname/LICENSE"
}
