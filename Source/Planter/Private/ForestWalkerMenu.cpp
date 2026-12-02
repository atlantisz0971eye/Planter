// The game's menu, which is on the device (AForestDevice::ShowMenu only shows it): the start and pause lists, and
// the settings reached from either: the picture (the engine's own settings), the camera, the sound, and the
// language model Yasmine speaks through (the player's own service, model and key; UForestLink keeps and sends them).

#include "ForestWalker.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "ForestDevice.h"
#include "ForestLink.h"
#include "ForestOptions.h"
#include "ForestSound.h"
#include "GameFramework/GameUserSettings.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Kismet/KismetSystemLibrary.h"

namespace
{
	UForestLink* MenuLink(const AActor* Actor)
	{
		const UGameInstance* GameInstance = Actor ? Actor->GetGameInstance() : nullptr;
		return GameInstance ? GameInstance->GetSubsystem<UForestLink>() : nullptr;
	}

	FString Say(const TCHAR* English, const TCHAR* InChinese)
	{
		return FString(Forest::Say(English, InChinese));
	}

	FString Percent(float Value)
	{
		return FString::Printf(TEXT("%d%%"), FMath::RoundToInt32(Value * 100.f));
	}

	FString OnOff(bool bOn)
	{
		return bOn ? Say(TEXT("ON"), TEXT("开")) : Say(TEXT("OFF"), TEXT("关"));
	}

	/** One step of a setting kept in Forest::Options(), on a grid of By counted up from Low, and saved. */
	void Step(float& Value, int32 Way, float By, float Low, float High)
	{
		Value = FMath::Clamp(Low + FMath::RoundToFloat((Value - Low) / By + Way) * By, Low, High);
		Forest::SaveOptions();
	}

	UGameUserSettings* Picture()
	{
		return GEngine ? GEngine->GetGameUserSettings() : nullptr;
	}
}

void AForestWalker::OpenMenu(EForestMenu Which)
{
	if (!Device)
	{
		return;
	}
	Menu = Which;
	MenuIndex = 0;
	MenuTrail.Reset();
	MenuSaid.Reset();
	Device->StopReading();
	ShowMenu();
	// Nothing in the forest moves while the device is being looked at.
	UForestLink* Link = MenuLink(this);
	if (Link && Link->IsPlayer() && Link->IsLive() && !Link->IsOver() && !bHoldingServer)
	{
		Link->SendHold(true);
		bHoldingServer = true;
	}
}

void AForestWalker::GoMenu(EForestMenu Which)
{
	MenuTrail.Emplace(Menu, MenuIndex);
	Menu = Which;
	MenuIndex = 0;
	MenuSaid.Reset();
	ShowMenu();
}

void AForestWalker::LeavePage(EForestMenu Page)
{
	if (Page == EForestMenu::Picture)
	{
		if (UGameUserSettings* Settings = Picture())
		{
			// The window and its size are changed once, on leaving the page, not at every step through the list.
			if (bPictureChanged && !GIsEditor)
			{
				Settings->ApplyResolutionSettings(false);
			}
			Settings->SaveSettings();
		}
		bPictureChanged = false;
	}
}

void AForestWalker::BackMenu()
{
	if (Menu == EForestMenu::None)
	{
		return;
	}
	LeavePage(Menu);
	if (MenuTrail.Num() > 0)
	{
		const TPair<EForestMenu, int32> Last = MenuTrail.Pop();
		Menu = Last.Key;
		MenuIndex = Last.Value;
		MenuSaid.Reset();
		ShowMenu();
	}
	else if (Menu == EForestMenu::Pause)
	{
		CloseMenu();
	}
	// (the menu before the first walk has nowhere to go back to)
}

void AForestWalker::CloseMenu()
{
	LeavePage(Menu);
	Menu = EForestMenu::None;
	MenuTrail.Reset();
	MenuNow.Reset();
	if (Device)
	{
		Device->HideMenu();
	}
}

void AForestWalker::ShowMenu()
{
	FString Title, Note;
	BuildMenu(Title, Note);
	MenuIndex = MenuNow.Num() > 0 ? FMath::Clamp(MenuIndex, 0, MenuNow.Num() - 1) : 0;
	TArray<FString> Lines;
	bool bValues = false;
	for (const FForestMenuLine& Line : MenuNow)
	{
		Lines.Add(Line.Text);
		bValues |= static_cast<bool>(Line.Turn);
	}
	if (Device)
	{
		// (what the last line names is whatever is in the hands: ReadHands shows the menu again when that changes)
		const FString Keys = Forest::UsingPad()
			? (bValues ? Say(TEXT("STICK    A    B: BACK"), TEXT("摇杆选择、调整    A 确认    B 返回")) : Say(TEXT("STICK    A    B: BACK"), TEXT("摇杆选择    A 确认    B 返回")))
			: (bValues ? Say(TEXT("W / S    A / D    CLICK"), TEXT("W / S 选择    A / D 调整    点击确认")) : Say(TEXT("W / S    CLICK"), TEXT("W / S 选择    点击确认")));
		Device->ShowMenu(Title, Lines, MenuIndex, Keys, Note);
	}
}

void AForestWalker::ChooseMenu()
{
	if (!MenuNow.IsValidIndex(MenuIndex))
	{
		return;
	}
	AForestSound::Cue(this, EForestCue::MenuChoose);
	// (copied first: what a line does may redraw the menu, and the line with it)
	const TFunction<void()> Choose = MenuNow[MenuIndex].Choose;
	const TFunction<void(int32)> Turn = MenuNow[MenuIndex].Turn;
	if (Choose)
	{
		Choose();
	}
	else if (Turn)
	{
		Turn(1);
		ShowMenu();
	}
}

void AForestWalker::TurnMenu(int32 Way)
{
	if (!MenuNow.IsValidIndex(MenuIndex) || !MenuNow[MenuIndex].Turn || Way == 0)
	{
		return;
	}
	const TFunction<void(int32)> Turn = MenuNow[MenuIndex].Turn;
	Turn(Way > 0 ? 1 : -1);
	AForestSound::Cue(this, EForestCue::MenuMove);
	ShowMenu();
}

FString AForestWalker::Pasted() const
{
	FString Text = PasteInstead;
	if (Text.IsEmpty())
	{
		FPlatformApplicationMisc::ClipboardPaste(Text);
	}
	return Text.TrimStartAndEnd();
}

void AForestWalker::BuildMenu(FString& Title, FString& Note)
{
	MenuNow.Reset();
	Title = MenuTitle;
	UForestLink* Link = MenuLink(this);

	const auto Do = [this](const FString& Text, TFunction<void()> Choose) { MenuNow.Add({ Text, MoveTemp(Choose), nullptr }); };
	const auto Page = [this, &Do](const FString& Text, EForestMenu To) { Do(Text, [this, To]() { GoMenu(To); }); };
	const auto Value = [this](const FString& Name, const FString& Shown, TFunction<void(int32)> Turn)
	{
		MenuNow.Add({ FString::Printf(TEXT("%s  < %s >"), *Name, *Shown), nullptr, MoveTemp(Turn) });
	};
	const auto Back = [this, &Do]() { Do(Say(TEXT("BACK"), TEXT("返回")), [this]() { BackMenu(); }); };
	// The line names the language it is in; choosing it changes to the other.
	const auto Language = [this, &Do]()
	{
		Do(Say(TEXT("LANGUAGE: ENGLISH"), TEXT("语言：中文")), [this]()
		{
			if (UForestLink* Now = MenuLink(this))
			{
				Now->SetLanguage(Forest::Chinese() ? TEXT("en") : TEXT("zh"));
			}
			ShowMenu();
		});
	};
	const auto Leave = [this, &Do]()
	{
		Do(Say(TEXT("LEAVE"), TEXT("离开")), [this]()
		{
			UKismetSystemLibrary::QuitGame(this, Cast<APlayerController>(GetController()), EQuitPreference::Quit, false);
		});
	};

	FForestOptions& Set = Forest::Options();
	switch (Menu)
	{
	case EForestMenu::Start:
		Do(Say(TEXT("BEGIN"), TEXT("开始")), [this]()
		{
			CloseMenu();
			// Straight on, the device still held up: Yasmine speaks first.
			if (bBrief && Device)
			{
				// (the keys she names are those of whatever chose BEGIN: the mouse, the keys or a pad)
				TArray<FString> Pages;
				for (const FString& One : Forest::Chinese() && BriefingChinese.Num() > 0 ? BriefingChinese : Briefing)
				{
					Pages.Add(Told(One));
				}
				if (Pages.Num() > 0)
				{
					Device->Read(BriefingTitle, Pages);
				}
			}
		});
		Language();
		Page(Say(TEXT("SETTINGS"), TEXT("设置")), EForestMenu::Settings);
		Leave();
		break;

	case EForestMenu::Pause:
		Do(Say(TEXT("GO ON"), TEXT("继续")), [this]() { CloseMenu(); });
		Do(Say(TEXT("ANOTHER FOREST"), TEXT("换一片林子")), [this]()
		{
			CloseMenu();
			UForestLink* Now = MenuLink(this);
			if (Now && Now->IsPlayer() && Now->IsLive())
			{
				if (bHoldingServer)
				{
					Now->SendHold(false);
					bHoldingServer = false;
				}
				Now->SendReset();
			}
		});
		Language();
		Page(Say(TEXT("SETTINGS"), TEXT("设置")), EForestMenu::Settings);
		Leave();
		break;

	case EForestMenu::Settings:
		Title = Say(TEXT("SETTINGS"), TEXT("设置"));
		Page(Say(TEXT("PICTURE"), TEXT("画面")), EForestMenu::Picture);
		Page(Say(TEXT("CAMERA"), TEXT("镜头")), EForestMenu::Lens);
		Page(Say(TEXT("SOUND"), TEXT("声音")), EForestMenu::Sound);
		Page(Say(TEXT("CONTROLS"), TEXT("操控")), EForestMenu::Controls);
		Page(Say(TEXT("HER VOICE"), TEXT("她的声音")), EForestMenu::Voice);
		Back();
		break;

	case EForestMenu::Controls:
		Title = Say(TEXT("CONTROLS"), TEXT("操控"));
		Value(Say(TEXT("MOUSE"), TEXT("鼠标")), Percent(Set.Mouse), [&Set](int32 Way) { Step(Set.Mouse, Way, 0.1f, 0.3f, 2.f); });
		Value(Say(TEXT("PAD: LOOK"), TEXT("手柄：转向")), Percent(Set.Pad), [&Set](int32 Way) { Step(Set.Pad, Way, 0.1f, 0.3f, 2.f); });
		Value(Say(TEXT("PAD: UP IS"), TEXT("手柄：上推是")), Set.bPadFlip ? Say(TEXT("DOWN"), TEXT("低头")) : Say(TEXT("UP"), TEXT("抬头")), [&Set](int32) { Set.bPadFlip = !Set.bPadFlip; Forest::SaveOptions(); });
		Value(Say(TEXT("PAD: SHAKE"), TEXT("手柄：震动")), OnOff(Set.bShudder), [&Set](int32) { Set.bShudder = !Set.bShudder; Forest::SaveOptions(); });
		Back();
		break;

	case EForestMenu::Picture:
		Title = Say(TEXT("PICTURE"), TEXT("画面"));
		BuildPicture();
		Value(Say(TEXT("BRIGHTNESS"), TEXT("亮度")), Percent(Set.Brightness), [&Set](int32 Way)
		{
			Step(Set.Brightness, Way, 0.05f, 0.7f, 1.5f);
			Forest::ApplyBrightness();
		});
		Back();
		break;

	case EForestMenu::Lens:
		Title = Say(TEXT("CAMERA"), TEXT("镜头"));
		Value(Say(TEXT("SHAKE"), TEXT("晃动")), Percent(Set.Shake), [&Set](int32 Way) { Step(Set.Shake, Way, 0.1f, 0.f, 1.f); });
		Value(Say(TEXT("VIEW"), TEXT("视野")), FString::Printf(TEXT("%d"), FMath::RoundToInt32(Set.View)), [&Set](int32 Way) { Step(Set.View, Way, 4.f, 90.f, 118.f); });
		Value(Say(TEXT("GRAIN"), TEXT("噪点和色散")), OnOff(Set.bLens), [&Set](int32) { Set.bLens = !Set.bLens; Forest::SaveOptions(); });
		// Never off: the bending of the picture is how the door is found.
		Value(Say(TEXT("BENDING"), TEXT("画面弯曲")), Percent(Set.Bend), [&Set](int32 Way) { Step(Set.Bend, Way, 0.1f, 0.5f, 1.f); });
		Back();
		break;

	case EForestMenu::Sound:
		Title = Say(TEXT("SOUND"), TEXT("声音"));
		Value(Say(TEXT("ALL"), TEXT("总音量")), Percent(Set.Volume), [&Set](int32 Way) { Step(Set.Volume, Way, 0.1f, 0.f, 1.f); });
		Value(Say(TEXT("STEPS, BREATH"), TEXT("脚步和呼吸")), Percent(Set.Body), [&Set](int32 Way) { Step(Set.Body, Way, 0.1f, 0.f, 1.f); });
		Value(Say(TEXT("THE WOOD, HER CALL"), TEXT("林子和她的呼唤")), Percent(Set.Wood), [&Set](int32 Way) { Step(Set.Wood, Way, 0.1f, 0.f, 1.f); });
		Value(Say(TEXT("THE DEVICE"), TEXT("终端")), Percent(Set.Device), [&Set](int32 Way) { Step(Set.Device, Way, 0.1f, 0.f, 1.f); });
		Back();
		break;

	case EForestMenu::Voice:
		Title = Say(TEXT("HER VOICE"), TEXT("她的声音"));
		BuildVoice(Note);
		Back();
		break;

	case EForestMenu::Services:
		Title = Say(TEXT("SERVICE"), TEXT("服务"));
		if (Link)
		{
			for (const TPair<FString, FString>& One : Link->GetModel().Providers)
			{
				const FString Id = One.Key;
				Do(Id == Link->GetModel().Provider ? FString::Printf(TEXT("[ %s ]"), *One.Value) : One.Value, [this, Id]()
				{
					if (UForestLink* Now = MenuLink(this))
					{
						Now->ChooseService(Id);
					}
					BackMenu();
				});
			}
		}
		Back();
		break;

	case EForestMenu::Models:
		Title = Say(TEXT("MODEL"), TEXT("模型"));
		Do(Say(TEXT("PASTE A NAME"), TEXT("粘贴模型名")), [this]()
		{
			const FString Name = Pasted();
			UForestLink* Now = MenuLink(this);
			if (Now && Name.Len() >= 2 && Name.Len() <= 120 && !Name.Contains(TEXT(" ")) && !Name.Contains(TEXT("\n")))
			{
				Now->SetModelName(Name);
				BackMenu();
			}
			else
			{
				MenuSaid = Forest::UsingPad() ? Say(TEXT("COPY THE NAME FIRST, THEN PRESS A"), TEXT("先复制模型名，再按 A")) : Say(TEXT("COPY THE NAME FIRST, THEN CLICK"), TEXT("先复制模型名，再点这里"));
				ShowMenu();
			}
		});
		if (Link)
		{
			for (const FString& Name : Link->GetModelNames())
			{
				Do(Name == Link->GetModel().Model ? FString::Printf(TEXT("[ %s ]"), *Name) : Name, [this, Name]()
				{
					if (UForestLink* Now = MenuLink(this))
					{
						Now->SetModelName(Name);
					}
					BackMenu();
				});
			}
			Note = !MenuSaid.IsEmpty() ? MenuSaid
				: Link->IsListingModels() ? Say(TEXT("ASKING THE SERVICE..."), TEXT("正在询问服务…"))
				: !Link->GetModelNote().IsEmpty() ? Link->GetModelNote()
				: Link->GetModelNames().Num() == 0 ? Say(TEXT("NO LIST. PASTE A NAME"), TEXT("没有列表，请粘贴模型名")) : FString();
		}
		Back();
		break;

	default:
		break;
	}
}

void AForestWalker::BuildPicture()
{
	UGameUserSettings* Settings = Picture();
	if (!Settings)
	{
		return;
	}
	const auto Value = [this](const FString& Name, const FString& Shown, TFunction<void(int32)> Turn)
	{
		MenuNow.Add({ FString::Printf(TEXT("%s  < %s >"), *Name, *Shown), nullptr, MoveTemp(Turn) });
	};

	const EWindowMode::Type Mode = Settings->GetFullscreenMode();
	Value(Say(TEXT("WINDOW"), TEXT("窗口")),
		Mode == EWindowMode::Fullscreen ? Say(TEXT("FULL SCREEN"), TEXT("全屏")) : Mode == EWindowMode::WindowedFullscreen ? Say(TEXT("BORDERLESS"), TEXT("无边框")) : Say(TEXT("WINDOW"), TEXT("窗口")),
		[this, Settings, Mode](int32 Way)
		{
			const EWindowMode::Type Order[] = { EWindowMode::Fullscreen, EWindowMode::WindowedFullscreen, EWindowMode::Windowed };
			int32 At = Mode == EWindowMode::Fullscreen ? 0 : Mode == EWindowMode::WindowedFullscreen ? 1 : 2;
			At = (At + Way + 3) % 3;
			Settings->SetFullscreenMode(Order[At]);
			bPictureChanged = true;
		});

	const FIntPoint Size = Settings->GetScreenResolution();
	Value(Say(TEXT("SIZE"), TEXT("分辨率")), FString::Printf(TEXT("%d x %d"), Size.X, Size.Y), [this, Settings, Size](int32 Way)
	{
		TArray<FIntPoint> Sizes;
		UKismetSystemLibrary::GetSupportedFullscreenResolutions(Sizes);
		if (Sizes.Num() == 0)
		{
			return;
		}
		// From the nearest of what the screen offers, one along.
		int32 At = 0;
		for (int32 I = 0; I < Sizes.Num(); ++I)
		{
			if (FMath::Abs(Sizes[I].X - Size.X) + FMath::Abs(Sizes[I].Y - Size.Y) < FMath::Abs(Sizes[At].X - Size.X) + FMath::Abs(Sizes[At].Y - Size.Y))
			{
				At = I;
			}
		}
		Settings->SetScreenResolution(Sizes[FMath::Clamp(At + Way, 0, Sizes.Num() - 1)]);
		bPictureChanged = true;
	});

	const int32 Level = Settings->GetOverallScalabilityLevel();
	const TCHAR* LevelNames[] = { TEXT("LOW"), TEXT("MEDIUM"), TEXT("HIGH"), TEXT("FULL") };
	const TCHAR* LevelNamesChinese[] = { TEXT("低"), TEXT("中"), TEXT("高"), TEXT("最高") };
	Value(Say(TEXT("QUALITY"), TEXT("画质")), Level >= 0 && Level <= 3 ? Say(LevelNames[Level], LevelNamesChinese[Level]) : Level > 3 ? Say(TEXT("FULL"), TEXT("最高")) : Say(TEXT("MIXED"), TEXT("自定")),
		[Settings, Level](int32 Way)
		{
			// (the engine ties a render scale to each level; the one chosen on the next line is kept)
			const float Scale = Settings->GetResolutionScaleNormalized();
			Settings->SetOverallScalabilityLevel(FMath::Clamp((Level < 0 ? 3 : FMath::Min(Level, 3)) + Way, 0, 3));
			Settings->SetResolutionScaleNormalized(Scale);
			Settings->ApplyNonResolutionSettings();
		});

	float ScaleNormalized = 1.f, ScaleValue = 100.f, ScaleLow = 0.f, ScaleHigh = 100.f;
	Settings->GetResolutionScaleInformationEx(ScaleNormalized, ScaleValue, ScaleLow, ScaleHigh);
	Value(Say(TEXT("RENDER"), TEXT("渲染比例")), FString::Printf(TEXT("%d%%"), FMath::RoundToInt32(ScaleValue)), [Settings, ScaleValue, ScaleHigh](int32 Way)
	{
		Settings->SetResolutionScaleValueEx(FMath::Clamp(FMath::RoundToFloat((ScaleValue + Way * 10.f) / 10.f) * 10.f, 50.f, FMath::Max(50.f, ScaleHigh)));
		Settings->ApplyNonResolutionSettings();
	});

	Value(Say(TEXT("VSYNC"), TEXT("垂直同步")), OnOff(Settings->IsVSyncEnabled()), [Settings](int32)
	{
		Settings->SetVSyncEnabled(!Settings->IsVSyncEnabled());
		Settings->ApplyNonResolutionSettings();
	});

	const float Limit = Settings->GetFrameRateLimit();
	Value(Say(TEXT("FRAME LIMIT"), TEXT("帧率上限")), Limit > 0.f ? FString::Printf(TEXT("%d"), FMath::RoundToInt32(Limit)) : Say(TEXT("NONE"), TEXT("无")), [Settings, Limit](int32 Way)
	{
		const float Limits[] = { 30.f, 60.f, 90.f, 120.f, 144.f, 0.f };
		int32 At = 5;
		for (int32 I = 0; I < 5; ++I)
		{
			if (Limit > 0.f && FMath::Abs(Limits[I] - Limit) < 1.f)
			{
				At = I;
			}
		}
		Settings->SetFrameRateLimit(Limits[FMath::Clamp(At + Way, 0, 5)]);
		Settings->ApplyNonResolutionSettings();
	});
}

void AForestWalker::BuildVoice(FString& Note)
{
	UForestLink* Link = MenuLink(this);
	if (!Link || !Link->IsPlayer() || !Link->IsLive() || !Link->GetModel().bKnown)
	{
		Note = Say(TEXT("NOT CONNECTED TO HER YET"), TEXT("还没有连上她"));
		return;
	}
	const FForestModel& Model = Link->GetModel();
	const auto Do = [this](const FString& Text, TFunction<void()> Choose) { MenuNow.Add({ Text, MoveTemp(Choose), nullptr }); };

	Do(FString::Printf(TEXT("%s: %s"), *Say(TEXT("SERVICE"), TEXT("服务")), *Model.Name), [this]() { GoMenu(EForestMenu::Services); });

	Do(FString::Printf(TEXT("%s: %s"), *Say(TEXT("MODEL"), TEXT("模型")), Model.Model.IsEmpty() ? *Say(TEXT("CHOOSE ONE"), TEXT("请选择")) : *Model.Model), [this]()
	{
		if (UForestLink* Now = MenuLink(this))
		{
			Now->ListModels();
		}
		GoMenu(EForestMenu::Models);
	});

	if (Model.Provider == TEXT("custom") || Model.Provider == TEXT("local"))
	{
		Do(FString::Printf(TEXT("%s: %s"), *Say(TEXT("ADDRESS"), TEXT("地址")), Model.BaseUrl.IsEmpty() ? *Say(TEXT("PASTE IT"), TEXT("请粘贴")) : *Model.BaseUrl), [this]()
		{
			const FString Address = Pasted();
			UForestLink* Now = MenuLink(this);
			if (Now && Address.StartsWith(TEXT("http")) && !Address.Contains(TEXT(" ")) && !Address.Contains(TEXT("\n")) && Address.Len() <= 300)
			{
				Now->SetModelAddress(Address);
				MenuSaid = Say(TEXT("ADDRESS TAKEN FROM THE CLIPBOARD"), TEXT("已从剪贴板取得地址"));
			}
			else
			{
				MenuSaid = Forest::UsingPad() ? Say(TEXT("COPY THE ADDRESS FIRST, THEN PRESS A"), TEXT("先复制地址，再按 A")) : Say(TEXT("COPY THE ADDRESS FIRST, THEN CLICK"), TEXT("先复制地址，再点这里"));
			}
			ShowMenu();
		});
	}

	// The key is never typed and never shown: it is taken from the clipboard, and only its last four characters are written here.
	const FString Tail = Link->GetKeyTail();
	const FString Key = !Tail.IsEmpty() ? FString::Printf(TEXT("....%s"), *Tail)
		: Model.bKeyless ? Say(TEXT("NOT NEEDED"), TEXT("不需要"))
		: Model.bHasKey ? Say(TEXT("HELD"), TEXT("已有"))
		: Say(TEXT("PASTE IT"), TEXT("请粘贴"));
	Do(FString::Printf(TEXT("%s: %s"), *Say(TEXT("KEY"), TEXT("密钥")), *Key), [this]()
	{
		UForestLink* Now = MenuLink(this);
		if (Now && Now->SetModelKey(Pasted()))
		{
			MenuSaid = Say(TEXT("KEY TAKEN FROM THE CLIPBOARD"), TEXT("已从剪贴板取得密钥"));
		}
		else
		{
			MenuSaid = Forest::UsingPad() ? Say(TEXT("COPY THE KEY FIRST, THEN PRESS A"), TEXT("先复制密钥，再按 A")) : Say(TEXT("COPY THE KEY FIRST, THEN CLICK"), TEXT("先复制密钥，再点这里"));
		}
		ShowMenu();
	});

	Do(Say(TEXT("ASK IT SOMETHING"), TEXT("测试")), [this]()
	{
		MenuSaid.Reset();
		if (UForestLink* Now = MenuLink(this))
		{
			Now->TestModel();
		}
	});

	MenuNow.Add({ FString::Printf(TEXT("%s  < %s >"), *Say(TEXT("USE IT"), TEXT("使用模型")), *OnOff(Model.bWanted)), nullptr, [this](int32)
	{
		if (UForestLink* Now = MenuLink(this))
		{
			Now->SetModelOn(!Now->GetModel().bWanted);
		}
	} });

	if (!Tail.IsEmpty())
	{
		Do(Say(TEXT("FORGET THE KEY"), TEXT("忘掉密钥")), [this]()
		{
			if (UForestLink* Now = MenuLink(this))
			{
				Now->ForgetModelKey();
			}
			MenuSaid = Say(TEXT("KEY FORGOTTEN"), TEXT("密钥已忘掉"));
			ShowMenu();
		});
	}

	if (!MenuSaid.IsEmpty())
	{
		Note = MenuSaid;
	}
	else
	{
		switch (Link->GetModelTest())
		{
		case EForestModelTest::Asking: Note = Say(TEXT("ASKING..."), TEXT("正在询问…")); break;
		case EForestModelTest::Answered: Note = FString::Printf(TEXT("%s (%s)"), *Say(TEXT("IT ANSWERED"), TEXT("它回答了")), *Link->GetModelNote()); break;
		case EForestModelTest::Failed: Note = FString::Printf(TEXT("%s: %s"), *Say(TEXT("NO ANSWER"), TEXT("没有回答")), *Link->GetModelNote()); break;
		default: Note = Model.bOn ? Say(TEXT("SHE SPEAKS THROUGH IT"), TEXT("她通过它说话")) : Say(TEXT("SHE SPEAKS FROM A FIXED LIST"), TEXT("她在念固定的句子")); break;
		}
	}
}
