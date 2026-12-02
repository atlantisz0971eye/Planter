// What the player has set for themselves on the device's settings pages, beyond what the engine keeps
// (window, resolution, quality: UGameUserSettings). Read wherever it applies, every frame; kept in
// GameUserSettings.ini under [Planter.Forest], beside the language.

#pragma once

#include "CoreMinimal.h"

struct FForestOptions
{
	/** How bright the picture is shown: 1 as made, 0.7 darker, 1.5 lighter (the display's gamma). */
	float Brightness = 1.f;
	/** How much the camera bobs, sways and drifts: 1 as made, 0 not at all. */
	float Shake = 1.f;
	/** The lens's field of view, degrees across. */
	float View = 118.f;
	/** The grain and the colour fringing of the lens. */
	bool bLens = true;
	/** How strongly the picture bends toward the door: 1 as made. Never off: it is how the door is found. */
	float Bend = 1.f;
	/** Mouse speed, times the game's own. */
	float Mouse = 1.f;
	/** How fast the pad's right stick turns the view, times the game's own; whether pushing it up looks down. */
	float Pad = 1.f;
	bool bPadFlip = false;
	/** Whether the pad shakes in the hands (a stumble, a trunk met, the door near). */
	bool bShudder = true;
	/** Loudness, 0..1: all of it, then the walker's own body, the wood (and her calls), and the device. */
	float Volume = 1.f;
	float Body = 1.f;
	float Wood = 1.f;
	float Device = 1.f;
};

namespace Forest
{
	/** The settings in force. Loaded from the saved file the first time they are asked for. */
	PLANTER_API FForestOptions& Options();
	PLANTER_API void SaveOptions();
	/** Puts Options().Brightness on the display (outside the editor, whose own picture it would change). */
	PLANTER_API void ApplyBrightness();

	/**
	 * Whether the last thing the player touched was a game pad, not the keys or the mouse. The walker keeps it up to
	 * date; whatever names a key on the screen (the pages, the menu's last line) asks it which name to use.
	 */
	PLANTER_API bool UsingPad();
	PLANTER_API void SetUsingPad(bool bPad);
}
