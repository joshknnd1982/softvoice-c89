# SoftVoice for Speech Dispatcher, on NixOS and Sona Linux.
#
#   nix-build -E 'with import <nixpkgs> { config.allowUnfree = true; }; callPackage ./package.nix { }'
#
# What it installs:
#   bin/sd_softvoice               the Speech Dispatcher module (linux/)
#   bin/softvoice-say       says a text without Speech Dispatcher
#   bin/softvoice-voice-setup   adds the voice to your own Speech Dispatcher
#   bin/softvoice-settings  the engine's own settings
# nixos-module.nix adds the voice for everybody on a computer.
#
# License: this repository gives no license for the engine, which was rebuilt
# from a commercial program or carries data from one (README.md), so the
# package says "unfree". The files in linux/ are under the MIT license.
{ lib, stdenv, python3, coreutils, pipewire }:

stdenv.mkDerivation {
  pname = "softvoice-speechd";
  version = "1.0.0";
  src = lib.cleanSource ./.;

  nativeBuildInputs = [ python3 ];
  dontConfigure = true;

  buildPhase = ''
    runHook preBuild
    make -j$NIX_BUILD_CORES CC=$CC libsvtts.a
    $CC -std=gnu11 -O2 -Wall -Wextra -Ilinux -Isrc -Invda/dll -o sd_softvoice \
      linux/sd_engine.c linux/adapter.c nvda/dll/svttsdll.c libsvtts.a -lpthread -lm
    runHook postBuild
  '';

  doCheck = true;
  checkPhase = ''
    runHook preCheck
    python3 linux/test_module.py ./sd_softvoice
    runHook postCheck
  '';

  installPhase = ''
    runHook preInstall
    install -Dm755 sd_softvoice $out/bin/sd_softvoice
    mkdir -p $out/libexec/speech-dispatcher-modules
    ln -s $out/bin/sd_softvoice $out/libexec/speech-dispatcher-modules/sd_softvoice
    install -Dm644 linux/softvoice.conf $out/etc/speech-dispatcher/modules/softvoice.conf
    for f in say settings voice-setup; do
      substitute linux/$f.sh $out/bin/softvoice-$f \
        --subst-var-by shell ${stdenv.shell} --subst-var out \
        --subst-var-by coreutils ${coreutils} \
        --subst-var-by module softvoice --subst-var-by command softvoice \
        --subst-var-by title "SoftVoice"
      chmod 755 $out/bin/softvoice-$f
    done
    mkdir -p $out/share/applications
    substitute linux/voice-setup.desktop $out/share/applications/softvoice-voice-setup.desktop \
      --subst-var-by command softvoice --subst-var-by title "SoftVoice"
    runHook postInstall
  '';

  passthru.speechdModules = [ "softvoice" ];

  meta = {
    description = "SoftVoice (1995), twenty American English voices, for Speech Dispatcher";
    homepage = "https://github.com/joshknnd1982/softvoice-c89";
    license = lib.licenses.unfree;
    platforms = [ "x86_64-linux" ];
    mainProgram = "softvoice-say";
  };
}
