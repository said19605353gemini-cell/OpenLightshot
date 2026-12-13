# BSD Kurulumu (FreeBSD / OpenBSD / NetBSD)

## FreeBSD (Hazır Paket veya Kaynaktan)
Hazır `.pkg` paketini Release sayfasından indirip kurabilirsiniz:
```sh
pkg add OpenLightshot-FreeBSD-amd64.pkg
```
Veya port/kaynak ile derlemek için:
```sh
pkg install cmake ninja qt6-base
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr/local
cmake --build build
su -m root -c 'cmake --install build'
```

## OpenBSD
`packaging/openbsd/Makefile` port tanımı veya doğrudan derleme:
```sh
pkg_add cmake ninja qt6-qtbase
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr/local
cmake --build build
doas cmake --install build
```

## NetBSD
```sh
pkgin install cmake ninja qt6-qtbase
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr/pkg
cmake --build build
doas cmake --install build
```
