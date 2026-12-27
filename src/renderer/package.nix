# The shared renderer: shaders through librashader, bezels, the BTREmu overlay. Emulators reach it through
# libbtremurendererloader at run time; the preload, window shim and Vulkan layer and stand-in link it.
{ lib, stdenv, btrcpy, nativePlan, btrcGpu, librashader, writeText, rendererRoot, vulkan-headers, libglvnd, moltenvk }:

let
  rendererSource = lib.fileset.toSource {
    root = rendererRoot;
    fileset = rendererRoot;
  };
  rendererHeader = import (rendererRoot + "/btremu_render_header.nix") { inherit writeText; };
in
stdenv.mkDerivation {
  pname = "btremu-renderer";
  version = "3";
  src = rendererSource;
  dontConfigure = true;
  allowSubstitutes = false;  # compiled by BTREmu, never a cache binary
  strictDeps = true;
  nativeBuildInputs = [ btrcpy nativePlan ];
  buildInputs = [ librashader btrcGpu vulkan-headers ] ++ lib.optionals stdenv.hostPlatform.isLinux [ libglvnd ] ++ lib.optionals stdenv.hostPlatform.isDarwin [ moltenvk ];

  # btrc's typed header reader resolves the declared native bindings before $CC
  # runs, so it needs the include paths too, not just the compile flags below.
  CPATH = lib.makeSearchPathOutput "dev" "include" ([ librashader btrcGpu vulkan-headers ]
    ++ lib.optionals stdenv.hostPlatform.isLinux [ libglvnd ]
    ++ lib.optionals stdenv.hostPlatform.isDarwin [ moltenvk ]);

  buildPhase = ''
    export HOME="$TMPDIR"  # btrcpy writes its cache under $HOME
    btrcpy libbtremurenderer.btrc -o btremu_renderer.c --strict-imports --no-cache --no-stdlib --no-dce \
      --emit-link-plan btremu_renderer.link.json
    # Resolve the scheduler and shared-context providers from the compiler's
    # plan on both hosts. Keep the emulator-facing ABI restricted to four calls.
    buildRenderer() {
      btrc-native-plan --plan btremu_renderer.link.json --generated-c btremu_renderer.c \
        --cc ${stdenv.cc}/bin/cc --optimization 2 --library shared \
        --compile-flag=-Wno-unused-function --compile-flag=-Wno-tautological-compare ${lib.optionalString stdenv.hostPlatform.isLinux "--compile-flag=-Wno-maybe-uninitialized"} \
        --compile-flag=-DLIBRA_RUNTIME_OPENGL=1 --compile-flag=-I"$PWD" \
        --link-flag=-L${librashader}/lib --link-flag=-Wl,-rpath,${librashader}/lib --link-flag=-lrashader "$@"
    }
  '' + (if stdenv.hostPlatform.isDarwin then ''
    printf '%s\n' _btremu_render_context_invalidate_gl _btremu_render_game_gl _btremu_render_post_ui_gl _btremu_render_passthrough_gl > exports.txt
    buildRenderer --output libbtremurenderer.dylib --install-name "$out/lib/libbtremurenderer.dylib" \
      --link-flag=-Wl,-exported_symbols_list,"$PWD/exports.txt"
    # DYLD_INSERT_LIBRARIES shim for standalone emulators: fullscreen on the frontend's Space, and an
    # OpenGL emulator (Dolphin) composed at -[NSOpenGLContext flushBuffer].
    cp ${rendererHeader} btremu_renderer.h
    btrcpy preload/btremu_window.btrc -o btremu_window.c --strict-imports --no-cache --no-stdlib --no-dce
    $CC -c btremu_window.c -o btremu_window.o -std=c11 -O2 -fPIC -Wall -Wno-unused-function -Wno-incompatible-function-pointer-types -I.
    $CC -dynamiclib -Wl,-init,_btremu_window_load -Wl,-exported_symbols_list,/dev/null -install_name "$out/lib/libbtremuwindow.dylib" \
      btremu_window.o -L. -lbtremurenderer -framework AppKit -framework CoreFoundation -lobjc -o libbtremuwindow.dylib
    # Stand-in for MoltenVK: Vulkan emulators compose at present (they load MoltenVK directly, never a layer).
    btrcpy vulkan/btremu_vulkan_metal.btrc -o btremu_vulkan_metal.c --strict-imports --no-cache --no-stdlib --no-dce
    $CC -c btremu_vulkan_metal.c -o btremu_vulkan_metal.o -std=c11 -O2 -fPIC -Wall -Wno-unused-function -Wno-incompatible-pointer-types \
      -Wno-incompatible-function-pointer-types -DVK_USE_PLATFORM_METAL_EXT -I.
    aliases=""
    for entry in GetInstanceProcAddr GetDeviceProcAddr CreateInstance DestroyInstance CreateDevice DestroyDevice CreateSwapchainKHR DestroySwapchainKHR QueuePresentKHR GetDeviceQueue GetDeviceQueue2; do
      aliases="$aliases -Wl,-alias,_btremu_vk$entry,_vk$entry"
    done
    $CC -dynamiclib btremu_vulkan_metal.o -L. -lbtremurenderer $aliases -Wl,-reexport_library,${moltenvk}/lib/libMoltenVK.dylib \
      -install_name "$out/lib/btremu-vulkan/libvulkan.dylib" -o libbtremuvulkan.dylib
    # The same stand-in for an app that bundles its own MoltenVK (Ryujinx): placed as its libMoltenVK.dylib,
    # it re-exports the original renamed beside it. Linked against a renamed copy, so nothing is modified
    # after the linker signs it.
    cp ${moltenvk}/lib/libMoltenVK.dylib libMoltenVK.real.dylib
    chmod u+w libMoltenVK.real.dylib
    install_name_tool -id @loader_path/libMoltenVK.real.dylib libMoltenVK.real.dylib
    $CC -dynamiclib btremu_vulkan_metal.o -L. -lbtremurenderer $aliases -Wl,-reexport_library,libMoltenVK.real.dylib \
      -install_name @loader_path/libMoltenVK.dylib -o libbtremuvulkan-beside.dylib
  '' else ''
    cat > exports.map <<'MAP'
    { global: btremu_render_context_invalidate_gl; btremu_render_game_gl; btremu_render_post_ui_gl; btremu_render_passthrough_gl; local: *; };
    MAP
    buildRenderer --output libbtremurenderer.so --install-name libbtremurenderer.so \
      --link-flag=-Wl,-z,defs --link-flag=-Wl,--version-script="$PWD/exports.map"
    # LD_PRELOAD shim for SDL2 + OpenGL emulators: composes at SDL_GL_SwapWindow.
    cp ${rendererHeader} btremu_renderer.h
    btrcpy preload/btremu_preload.btrc -o btremu_preload.c --strict-imports --no-cache --no-stdlib --no-dce
    $CC -c btremu_preload.c -o btremu_preload.o -std=c11 -O2 -fPIC -Wall -Wno-unused-function -D_GNU_SOURCE -I.
    cat > preload.map <<'MAP'
    { global: SDL_GL_SwapWindow; eglSwapBuffers; glXSwapBuffers; XIQueryPointer; local: *; };
    MAP
    $CC -shared -Wl,-soname,libbtremupreload.so -Wl,--version-script=preload.map \
      btremu_preload.o -L. -Wl,-rpath,$out/lib -lbtremurenderer -ldl -o libbtremupreload.so
    # LD_PRELOAD shim for Xcursor-themed emulators that unhide with XUndefineCursor / None (wxGTK/Cemu).
    btrcpy preload/btremu_cursor_preload.btrc -o btremu_cursor_preload.c --strict-imports --no-cache --no-stdlib --no-dce
    $CC -c btremu_cursor_preload.c -o btremu_cursor_preload.o -std=c11 -O2 -fPIC -Wall -Wno-unused-function -D_GNU_SOURCE -I.
    cat > cursor_preload.map <<'MAP'
    { global: XDefineCursor; XUndefineCursor; XIDefineCursor; XIUndefineCursor; local: *; };
    MAP
    $CC -shared -Wl,-soname,libbtremucursor.so -Wl,--version-script=cursor_preload.map \
      btremu_cursor_preload.o -ldl -o libbtremucursor.so
    # Vulkan layer for Vulkan emulators: composes into the swapchain image at present.
    btrcpy vulkan/btremu_vulkan_layer.btrc -o btremu_vulkan_layer.c --strict-imports --no-cache --no-stdlib --no-dce
    $CC -c btremu_vulkan_layer.c -o btremu_vulkan_layer.o -std=c11 -O2 -fPIC -Wall -Wno-unused-function -Wno-incompatible-pointer-types -D_GNU_SOURCE -I. -Ipreload
    cat > vulkan.map <<'MAP'
    { global: btremu_vkGetInstanceProcAddr; btremu_vkGetDeviceProcAddr; btremu_touch_unmap; btremu_pointer_sample; local: *; };
    MAP
    $CC -shared -Wl,-soname,libbtremuvulkan.so -Wl,--version-script=vulkan.map \
      btremu_vulkan_layer.o -L. -Wl,-rpath,$out/lib -lbtremurenderer -lEGL -ldl -o libbtremuvulkan.so
  '');

  installPhase = ''
    mkdir -p "$out/include" "$out/lib"
    cp ${rendererHeader} "$out/include/btremu_renderer.h"
  '' + (if stdenv.hostPlatform.isDarwin then ''
    cp libbtremurenderer.dylib "$out/lib/libbtremurenderer.dylib"
    cp libbtremuwindow.dylib "$out/lib/libbtremuwindow.dylib"
    mkdir -p "$out/lib/btremu-vulkan"
    cp libbtremuvulkan.dylib "$out/lib/btremu-vulkan/libvulkan.dylib"
    mkdir -p "$out/lib/btremu-vulkan/beside"
    cp libbtremuvulkan-beside.dylib "$out/lib/btremu-vulkan/beside/libMoltenVK.dylib"
    ln -s libbtremurenderer.dylib "$out/lib/libbtremurenderer.so"  # one BTREMU_RENDERER_LIBRARY path on every platform
  '' else ''
    cp libbtremurenderer.so "$out/lib/libbtremurenderer.so"
    cp libbtremupreload.so "$out/lib/libbtremupreload.so"
    cp libbtremucursor.so "$out/lib/libbtremucursor.so"
    cp libbtremuvulkan.so "$out/lib/libbtremuvulkan.so"
    mkdir -p "$out/share/vulkan/explicit_layer.d"
    cat > "$out/share/vulkan/explicit_layer.d/btremu_compositor.json" <<JSON
    {
      "file_format_version": "1.0.0",
      "layer": {
        "name": "VK_LAYER_BTREMU_compositor",
        "type": "GLOBAL",
        "library_path": "$out/lib/libbtremuvulkan.so",
        "api_version": "1.3.0",
        "implementation_version": "1",
        "description": "BTREmu bezels and shaders, drawn into the swapchain image at present",
        "functions": { "vkGetInstanceProcAddr": "btremu_vkGetInstanceProcAddr", "vkGetDeviceProcAddr": "btremu_vkGetDeviceProcAddr" }
      }
    }
    JSON
  '');

  doInstallCheck = true;
  installCheckPhase = ''
  '' + lib.optionalString (!stdenv.hostPlatform.isDarwin) ''
    nm -D --defined-only "$out/lib/libbtremurenderer.so" | awk '{ print $3 }' | sort > actual
    printf '%s\n' btremu_render_context_invalidate_gl btremu_render_game_gl btremu_render_post_ui_gl btremu_render_passthrough_gl | sort > expected
    cmp expected actual
  '' + ''
    btrcpy loader/loader_probe.btrc -o loader_probe.c --strict-imports --no-cache --no-stdlib --no-dce  # emulators link the loader: prove it forwards
    $CC loader_probe.c -std=c11 -O1 -o loader_probe -ldl
    test "$(BTREMU_RENDERER_LIBRARY="$out/lib/libbtremurenderer.so" ./loader_probe)" = "-1"
    test "$(BTREMU_RENDERER_LIBRARY=/nonexistent/libbtremurenderer.so ./loader_probe 2>/dev/null)" = "0"
  '';

  passthru = { abi = 3; header = rendererHeader; };
  meta.description = "BTREmu direct in-process OpenGL renderer";
}
