// SPDX-License-Identifier: MIT
// Everything that is not the same in GNOME 45 to 51, and nothing else. Read in the source of each of them: 45.10, 46.0, 47.10, 48.8,
// 49.10, 50.7 and 51.2 of GNOME Shell, and the last release of Mutter that goes with it. For a new GNOME start here.
import Clutter from 'gi://Clutter';
import Cogl from 'gi://Cogl';
import GObject from 'gi://GObject';
import Meta from 'gi://Meta';
import Shell from 'gi://Shell';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';

// The lens is round: what is beyond its edge goes away, and the edge is a white ring. lens: the size of the picture, the radius,
// the ring, all in units of the stage, and the pixels per unit. Clutter gives an effect a picture that is 3 units
// larger than the actor, which begins 2 units further in (_clutter_actor_box_enlarge_for_effects, the same in all of them).
const {FRAGMENT} = Cogl.SnippetHook ?? Shell.SnippetHook;  // up to 47 the shell has a copy of its own, in case Cogl does not show its
const DECLARATIONS = 'uniform vec4 lens;';
const CODE = `
  float far = length(cogl_tex_coord_in[0].xy * lens.x - vec2((lens.x + 1.0) / 2.0));
  float inside = clamp((lens.y - far) * lens.w + 0.5, 0.0, 1.0);
  float shown = clamp((lens.y + lens.z - far) * lens.w + 0.5, 0.0, 1.0) * cogl_color_in.a;
  vec3 seen = mix(vec3(1.0), cogl_color_out.rgb / max(cogl_color_in.a, 0.001), inside);
  cogl_color_out = vec4(seen * shown, shown);`;

// Colours are multiplied by their alpha in both. (Shell.GLSLEffect means to ask for something else, but Cogl does not take that: it needs
// a rule for the alpha, too.)
const Round = Shell.GLSLEffect
  ? GObject.registerClass(class FreelightRound extends Shell.GLSLEffect {  // up to 50
    vfunc_build_pipeline() {
      this.add_glsl_snippet(FRAGMENT, DECLARATIONS, CODE, false);
    }

    setLens(numbers) {
      this.set_uniform_float(this.get_uniform_location('lens'), 4, numbers);
    }
  })
  : GObject.registerClass(class FreelightRound extends Clutter.ShaderEffect {  // from 51 on
    vfunc_get_static_snippet() {
      return Cogl.Snippet.new(FRAGMENT, DECLARATIONS, CODE);
    }

    setLens(numbers) {
      this.set_uniform_float('lens', 4, numbers);
    }
  });

export const compat = {
  // Whoever is alone on a screen may be shown past the compositor, and so past us. false: not now. Each has to be taken back once.
  letPast(yes) {
    const c = global.compositor;
    if (c.disable_unredirect)  // from 48 on
      yes ? c.enable_unredirect() : c.disable_unredirect();
    else
      yes ? Meta.enable_unredirect_for_display(global.display) : Meta.disable_unredirect_for_display(global.display);
  },

  // Asked of the display up to 47, of the backend from 48 on.
  tracker: () => global.backend.get_cursor_tracker?.() ?? Meta.CursorTracker.get_for_display(global.display),

  hidePointer(tracker, hide) {
    if (tracker.inhibit_cursor_visibility)  // from 49 on: it counts, so each has to be taken back once
      hide ? tracker.inhibit_cursor_visibility() : tracker.uninhibit_cursor_visibility();
    else
      tracker.set_pointer_visible(!hide);
  },
  // Up to 48 anybody may show it again.
  keepHidden(tracker) {
    if (!tracker.inhibit_cursor_visibility && tracker.get_pointer_visible())
      tracker.set_pointer_visible(false);
  },

  seat() {
    const context = global.stage.get_context?.();  // from 47 on; the other way ends with 50
    return (context ? context.get_backend() : Clutter.get_default_backend()).get_default_seat();
  },

  // From 47 on GNOME says when a key is let go of. It matters from 49 on, where a key that is held is told to programs again and again.
  tellsRelease: Meta.KeyBindingFlags.TRIGGER_RELEASE !== undefined,
  escFlags() {
    const f = Meta.KeyBindingFlags;
    return f.IGNORE_AUTOREPEAT | f.NON_MASKABLE | (f.TRIGGER_RELEASE ?? 0);
  },

  // Up to 46 it tells nobody, and passes the release on to the program, though that has never heard of the press. Impress ends its show with
  // that alone. So from the press on everything goes to GNOME itself, until the key is let go of. Returns what ends it.
  untilRelease(released) {
    if (this.tellsRelease)
      return () => {};
    const grab = global.stage.grab(Main.uiGroup);
    const id = Main.uiGroup.connect('captured-event', (_a, event) => {
      const type = event.type();
      if (type === Clutter.EventType.KEY_RELEASE)
        released();
      return type === Clutter.EventType.KEY_RELEASE || type === Clutter.EventType.KEY_PRESS;
    });
    return () => {
      grab.dismiss();
      Main.uiGroup.disconnect(id);
    };
  },

  roundLens: numbers => {
    const effect = new Round();
    effect.setLens(numbers);
    return effect;
  },
};
