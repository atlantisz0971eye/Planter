#include "ForestOptions.h"

#include "Engine/Engine.h"
#include "Misc/ConfigCacheIni.h"

namespace
{
	const TCHAR* OptionsSection = TEXT("Planter.Forest");
	FForestOptions GOptions;
	bool bOptionsLoaded = false;
	bool bPadInHand = false;

	void Read(const TCHAR* Key, float& Value, float Low, float High)
	{
		float Saved = Value;
		if (GConfig && GConfig->GetFloat(OptionsSection, Key, Saved, GGameUserSettingsIni))
		{
			Value = FMath::Clamp(Saved, Low, High);
		}
	}
}

FForestOptions& Forest::Options()
{
	if (!bOptionsLoaded)
	{
		bOptionsLoaded = true;
		Read(TEXT("Brightness"), GOptions.Brightness, 0.7f, 1.5f);
		Read(TEXT("Shake"), GOptions.Shake, 0.f, 1.f);
		Read(TEXT("View"), GOptions.View, 90.f, 118.f);
		Read(TEXT("Bend"), GOptions.Bend, 0.5f, 1.f);
		Read(TEXT("Mouse"), GOptions.Mouse, 0.3f, 2.f);
		Read(TEXT("Pad"), GOptions.Pad, 0.3f, 2.f);
		Read(TEXT("Volume"), GOptions.Volume, 0.f, 1.f);
		Read(TEXT("VolumeBody"), GOptions.Body, 0.f, 1.f);
		Read(TEXT("VolumeWood"), GOptions.Wood, 0.f, 1.f);
		Read(TEXT("VolumeDevice"), GOptions.Device, 0.f, 1.f);
		if (GConfig)
		{
			GConfig->GetBool(OptionsSection, TEXT("Lens"), GOptions.bLens, GGameUserSettingsIni);
			GConfig->GetBool(OptionsSection, TEXT("PadFlip"), GOptions.bPadFlip, GGameUserSettingsIni);
			GConfig->GetBool(OptionsSection, TEXT("PadShudder"), GOptions.bShudder, GGameUserSettingsIni);
		}
		ApplyBrightness();
	}
	return GOptions;
}

void Forest::SaveOptions()
{
	if (!GConfig)
	{
		return;
	}
	const FForestOptions& O = Options();
	GConfig->SetFloat(OptionsSection, TEXT("Brightness"), O.Brightness, GGameUserSettingsIni);
	GConfig->SetFloat(OptionsSection, TEXT("Shake"), O.Shake, GGameUserSettingsIni);
	GConfig->SetFloat(OptionsSection, TEXT("View"), O.View, GGameUserSettingsIni);
	GConfig->SetBool(OptionsSection, TEXT("Lens"), O.bLens, GGameUserSettingsIni);
	GConfig->SetFloat(OptionsSection, TEXT("Bend"), O.Bend, GGameUserSettingsIni);
	GConfig->SetFloat(OptionsSection, TEXT("Mouse"), O.Mouse, GGameUserSettingsIni);
	GConfig->SetFloat(OptionsSection, TEXT("Pad"), O.Pad, GGameUserSettingsIni);
	GConfig->SetBool(OptionsSection, TEXT("PadFlip"), O.bPadFlip, GGameUserSettingsIni);
	GConfig->SetBool(OptionsSection, TEXT("PadShudder"), O.bShudder, GGameUserSettingsIni);
	GConfig->SetFloat(OptionsSection, TEXT("Volume"), O.Volume, GGameUserSettingsIni);
	GConfig->SetFloat(OptionsSection, TEXT("VolumeBody"), O.Body, GGameUserSettingsIni);
	GConfig->SetFloat(OptionsSection, TEXT("VolumeWood"), O.Wood, GGameUserSettingsIni);
	GConfig->SetFloat(OptionsSection, TEXT("VolumeDevice"), O.Device, GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}

bool Forest::UsingPad()
{
	return bPadInHand;
}

void Forest::SetUsingPad(bool bPad)
{
	bPadInHand = bPad;
}

void Forest::ApplyBrightness()
{
	// The engine's display gamma is one number for the whole program, the editor's own windows included.
	if (GEngine && !GIsEditor)
	{
		GEngine->DisplayGamma = 2.2f * FMath::Clamp(GOptions.Brightness, 0.7f, 1.5f);
	}
}
