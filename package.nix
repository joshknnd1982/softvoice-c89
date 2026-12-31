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
    # The four original releases of the engine, side by side: in each one only
    # the interface stays visible, with the release in front of its names.
    for r in dec94 apr95 jul95 oct95; do
      mkdir -p releases/$r
      for c in src/sv_*.c nvda/dll/svttsdll.c; do
        $CC -O2 -fPIC -DSV_''${r^^} -c -o releases/$r/$(basename $c .c).o $c &
      done
      wait
      $CC -r -nostdlib -o releases/$r.o releases/$r/*.o
      $OBJCOPY --wildcard --keep-global-symbol='svd_*' releases/$r.o
      $NM -g --defined-only releases/$r.o | while read -r _ _ name; do echo "$name ''${r}_$name"; done > releases/$r.names
      $OBJCOPY --redefine-syms=releases/$r.names releases/$r.o
    done
    $CC -std=gnu11 -O2 -Wall -Wextra -Ilinux -Isrc -Invda/dll -o sd_softvoice \
      linux/sd_engine.c linux/adapter.c releases/*.o -lpthread -lm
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
