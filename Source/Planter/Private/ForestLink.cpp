#include "ForestLink.h"

#include "Misc/ConfigCacheIni.h"

#include "Async/Async.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "IWebSocket.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "TimerManager.h"
#include "WebSocketsModule.h"

DEFINE_LOG_CATEGORY(LogForest);

// ---------- FForestSpace ----------

double FForestSpace::WallAt(double Theta) const
{
	const int32 N = R.Num();
	if (N == 0)
	{
		return 0.0;
	}
	double Turn = FMath::Fmod(Theta / UE_DOUBLE_TWO_PI, 1.0);
	if (Turn < 0.0)
	{
		Turn += 1.0;
	}
	const double U = FMath::Fmod(Turn, 1.0) * N;
	const int32 Floor = FMath::FloorToInt32(U);
	const int32 I = Floor % N;
	const double F = U - Floor;
	return R[I] * (1.0 - F) + R[(I + 1) % N] * F;
}

bool FForestSpace::Contains(double X, double Y, double Margin) const
{
	if (!bValid)
	{
		return true;
	}
	const double Dx = X - Cx;
	const double Dy = Y - Cy;
	return FMath::Sqrt(Dx * Dx + Dy * Dy) <= WallAt(FMath::Atan2(Dy, Dx)) - Margin;
}

// ---------- JSON helpers ----------

namespace
{
	double Num(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field, double Default = 0.0)
	{
		double Value = Default;
		if (Obj.IsValid())
		{
			Obj->TryGetNumberField(Field, Value);
		}
		return Value;
	}

	FString Str(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field)
	{
		FString Value;
		if (Obj.IsValid())
		{
			Obj->TryGetStringField(Field, Value);
		}
		return Value;
	}

	bool Flag(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field, bool Default = false)
	{
		bool Value = Default;
		if (Obj.IsValid())
		{
			Obj->TryGetBoolField(Field, Value);
		}
		return Value;
	}

	TSharedPtr<FJsonObject> Child(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field)
	{
		const TSharedPtr<FJsonObject>* Found = nullptr;
		if (Obj.IsValid() && Obj->TryGetObjectField(Field, Found) && Found)
		{
			return *Found;
		}
		return nullptr;
	}

	const TArray<TSharedPtr<FJsonValue>>& List(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field)
	{
		static const TArray<TSharedPtr<FJsonValue>> Empty;
		const TArray<TSharedPtr<FJsonValue>>* Found = nullptr;
		if (Obj.IsValid() && Obj->TryGetArrayField(Field, Found) && Found)
		{
			return *Found;
		}
		return Empty;
	}

	void ReadNumbers(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field, TArray<double>& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>& Values = List(Obj, Field);
		Out.Reset(Values.Num());
		for (const TSharedPtr<FJsonValue>& Value : Values)
		{
			Out.Add(Value.IsValid() ? Value->AsNumber() : 0.0);
		}
	}

	bool ReadCell(const TSharedPtr<FJsonValue>& Value, FForestCell& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* W = nullptr;
		if (!Value.IsValid() || !Value->TryGetArray(W) || !W || W->Num() < 8)
		{
			return false;
		}
		const TArray<TSharedPtr<FJsonValue>>& V = *W;
		Out.X = FMath::RoundToInt32(V[0]->AsNumber());
		Out.Y = FMath::RoundToInt32(V[1]->AsNumber());
		Out.Born = FMath::RoundToInt32(V[2]->AsNumber());
		Out.H = static_cast<float>(V[3]->AsNumber());
		Out.A = static_cast<float>(V[4]->AsNumber());
		Out.W = static_cast<float>(V[5]->AsNumber());
		Out.Species = FMath::RoundToInt32(V[6]->AsNumber());
		Out.Seed = FMath::RoundToInt32(V[7]->AsNumber());
		return true;
	}

	void ReadCells(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field, TArray<FForestCell>& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>& Values = List(Obj, Field);
		Out.Reset(Values.Num());
		for (const TSharedPtr<FJsonValue>& Value : Values)
		{
			FForestCell Cell;
			if (ReadCell(Value, Cell))
			{
				Out.Add(Cell);
			}
		}
	}

	void ReadSpace(const TSharedPtr<FJsonObject>& Obj, FForestSpace& Out)
	{
		Out = FForestSpace();
		if (!Obj.IsValid())
		{
			return;
		}
		ReadNumbers(Obj, TEXT("r"), Out.R);
		Out.bValid = Out.R.Num() > 0;
		Out.Cx = Num(Obj, TEXT("cx"), 0.5);
		Out.Cy = Num(Obj, TEXT("cy"), 0.5);
		Out.REq = Num(Obj, TEXT("rEq"));
		Out.Min = Num(Obj, TEXT("min"));
		Out.Max = Num(Obj, TEXT("max"));
		Out.Pressure = Num(Obj, TEXT("pressure"));
		Out.Spread = Num(Obj, TEXT("spread"));
	}

	void ReadDoor(const TSharedPtr<FJsonObject>& Obj, FForestDoor& Out)
	{
		Out = FForestDoor();
		if (!Obj.IsValid())
		{
			return;
		}
		Out.X = Num(Obj, TEXT("x"));
		Out.Y = Num(Obj, TEXT("y"));
		Out.M = Num(Obj, TEXT("m"));
		if (const TSharedPtr<FJsonObject> Jump = Child(Obj, TEXT("jumpFrom")))
		{
			Out.bJumped = true;
			Out.JumpX = Num(Jump, TEXT("x"));
			Out.JumpY = Num(Jump, TEXT("y"));
		}
	}

	void ReadOver(const TSharedPtr<FJsonObject>& Obj, FForestOver& Out)
	{
		Out = FForestOver();
		if (!Obj.IsValid())
		{
			return;
		}
		Out.bValid = true;
		Out.Reason = Str(Obj, TEXT("reason"));
		Out.Gen = FMath::RoundToInt32(Num(Obj, TEXT("gen")));
		Out.Seconds = FMath::RoundToInt32(Num(Obj, TEXT("seconds")));
		Out.Distance = FMath::RoundToInt32(Num(Obj, TEXT("distance")));
		Out.Peak = Num(Obj, TEXT("peak"));
		Out.Pushes = FMath::RoundToInt32(Num(Obj, TEXT("pushes")));
		Out.Blocked = FMath::RoundToInt32(Num(Obj, TEXT("blocked")));

		const TSharedPtr<FJsonObject> Planted = Child(Obj, TEXT("planted"));
		Out.PlantedHuman = FMath::RoundToInt32(Num(Planted, TEXT("human")));
		Out.PlantedAi = FMath::RoundToInt32(Num(Planted, TEXT("ai")));

		const TSharedPtr<FJsonObject> Rescue = Child(Obj, TEXT("rescue"));
		Out.RescueTries = FMath::RoundToInt32(Num(Rescue, TEXT("tries")));
		Out.RescueFreed = FMath::RoundToInt32(Num(Rescue, TEXT("freed")));
		Out.RescueFailed = FMath::RoundToInt32(Num(Rescue, TEXT("failed")));

		const TSharedPtr<FJsonObject> Mind = Child(Obj, TEXT("mind"));
		Out.MindP = Num(Mind, TEXT("P"));
		Out.MindA = Num(Mind, TEXT("A"));
		Out.MindD = Num(Mind, TEXT("D"));
		Out.MindFrus = Num(Mind, TEXT("frus"));

		for (const TSharedPtr<FJsonValue>& Value : List(Obj, TEXT("epilogue")))
		{
			FString Line;
			if (Value.IsValid() && Value->TryGetString(Line) && !Line.IsEmpty())
			{
				Out.Epilogue.Add(Line);
			}
		}

		if (const TSharedPtr<FJsonObject> Law = Child(Obj, TEXT("law")))
		{
			Out.bHasLaw = true;
			Out.ImpJumps = FMath::RoundToInt32(Num(Law, TEXT("impJumps")));
			ReadNumbers(Law, TEXT("pBirth"), Out.PBirth);
			ReadNumbers(Law, TEXT("pSurvive"), Out.PSurvive);
			for (const TSharedPtr<FJsonValue>& Value : List(Law, TEXT("history")))
			{
				const TSharedPtr<FJsonObject>* Entry = nullptr;
				if (Value.IsValid() && Value->TryGetObject(Entry) && Entry)
				{
					FForestLawChange Change;
					Change.Gen = FMath::RoundToInt32(Num(*Entry, TEXT("gen")));
					Change.Lever = Str(*Entry, TEXT("lever"));
					Change.From = Num(*Entry, TEXT("from"));
					Change.To = Num(*Entry, TEXT("to"));
					Change.Because = Str(*Entry, TEXT("because"));
					Out.History.Add(MoveTemp(Change));
				}
			}
		}
	}

	void ReadPose(const TSharedPtr<FJsonObject>& Obj, FForestPlayerPose& Out)
	{
		Out = FForestPlayerPose();
		Out.X = Num(Obj, TEXT("x"), 0.5);
		Out.Y = Num(Obj, TEXT("y"), 0.5);
		Out.H = Num(Obj, TEXT("h"));
		Out.bBlocked = Flag(Obj, TEXT("blocked"));
		Out.bWall = Flag(Obj, TEXT("wall"));
	}

	float SpeciesHue(const TSharedPtr<FJsonObject>& Species)
	{
		return static_cast<float>(Num(Child(Species, TEXT("params")), TEXT("hue")));
	}
}

// ---------- UForestLink ----------

void UForestLink::Deinitialize()
{
	Disconnect();
	Super::Deinitialize();
}

void UForestLink::Connect(const FString& InUrl)
{
	Disconnect();
	Url = InUrl;
	bWanted = true;
	bEnded = false;
	Open();
}

void UForestLink::Disconnect()
{
	bWanted = false;
	++Serial;
	if (const UGameInstance* GameInstance = GetGameInstance())
	{
		GameInstance->GetTimerManager().ClearTimer(ReconnectTimer);
	}
	if (Socket.IsValid())
	{
		// Callbacks still pending on this socket are dropped by the Serial check in Open().
		if (Socket->IsConnected())
		{
			Socket->Close();
		}
		Socket.Reset();
	}
	if (bConnected)
	{
		bConnected = false;
		OnStateChanged.Broadcast();
	}
}

void UForestLink::Open()
{
	FModuleManager::LoadModuleChecked<FWebSocketsModule>(TEXT("WebSockets"));

	const int32 MySerial = ++Serial;
	const TWeakObjectPtr<UForestLink> WeakThis(this);

	// The socket's callbacks may arrive on another thread: always hop to the game thread first,
	// and drop anything that belongs to a socket we have already abandoned.
	const auto OnGameThread = [WeakThis, MySerial](TFunction<void(UForestLink&)> Work)
	{
		auto Run = [WeakThis, MySerial, Work = MoveTemp(Work)]()
		{
			if (UForestLink* Link = WeakThis.Get(); Link && Link->Serial == MySerial)
			{
				Work(*Link);
			}
		};
		if (IsInGameThread())
		{
			Run();
		}
		else
		{
			AsyncTask(ENamedThreads::GameThread, MoveTemp(Run));
		}
	};

	UE_LOG(LogForest, Log, TEXT("Connecting to %s"), *Url);
	Socket = FWebSocketsModule::Get().CreateWebSocket(Url, FString(TEXT("ws")));

	Socket->OnConnected().AddLambda([OnGameThread]()
	{
		OnGameThread([](UForestLink& Link)
		{
			UE_LOG(LogForest, Log, TEXT("Connected to the mind server"));
			Link.bConnected = true;
			Link.OnStateChanged.Broadcast();
		});
	});
	Socket->OnConnectionError().AddLambda([OnGameThread](const FString& Error)
	{
		OnGameThread([Error](UForestLink& Link)
		{
			UE_LOG(LogForest, Warning, TEXT("Connection failed: %s"), *Error);
			Link.bConnected = false;
			Link.OnStateChanged.Broadcast();
			Link.ScheduleReconnect();
		});
	});
	Socket->OnClosed().AddLambda([OnGameThread](int32 StatusCode, const FString& Reason, bool bWasClean)
	{
		OnGameThread([StatusCode, Reason](UForestLink& Link)
		{
			UE_LOG(LogForest, Warning, TEXT("Connection closed (%d %s)"), StatusCode, *Reason);
			Link.bConnected = false;
			Link.OnStateChanged.Broadcast();
			Link.ScheduleReconnect();
		});
	});
	Socket->OnMessage().AddLambda([OnGameThread](const FString& Text)
	{
		OnGameThread([Text](UForestLink& Link)
		{
			Link.Dispatch(Text);
		});
	});

	Socket->Connect();
}

void UForestLink::ScheduleReconnect()
{
	// A finished replay closes the socket on purpose: do not loop it.
	if (!bWanted || bEnded)
	{
		return;
	}
	if (const UGameInstance* GameInstance = GetGameInstance())
	{
		UE_LOG(LogForest, Log, TEXT("Reconnecting in 3 s"));
		GameInstance->GetTimerManager().SetTimer(ReconnectTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			if (bWanted)
			{
				Open();
			}
		}), 3.f, false);
	}
}

void UForestLink::Send(const FString& Text)
{
	if (Socket.IsValid() && Socket->IsConnected())
	{
		Socket->Send(Text);
	}
}

void UForestLink::SendPose(double X, double Y, double H, bool bBlocked, bool bWall)
{
	Send(FString::Printf(TEXT("{\"t\":\"pose\",\"x\":%.3f,\"y\":%.3f,\"h\":%.4f,\"blocked\":%s,\"wall\":%s}"),
		X, Y, H, bBlocked ? TEXT("true") : TEXT("false"), bWall ? TEXT("true") : TEXT("false")));
}

void UForestLink::SendReset()
{
	UE_LOG(LogForest, Log, TEXT("Asking for a new forest"));
	Send(TEXT("{\"t\":\"reset\"}"));
}

namespace
{
	bool GForestChinese = false;
	const TCHAR* LanguageSection = TEXT("Planter.Forest");
}

bool Forest::Chinese()
{
	return GForestChinese;
}

void Forest::SetChinese(bool bInChinese)
{
	GForestChinese = bInChinese;
}

void UForestLink::SetLanguage(const FString& InLanguage, bool bSave)
{
	Language = InLanguage == TEXT("zh") ? TEXT("zh") : TEXT("en");
	Forest::SetChinese(Language == TEXT("zh"));
	if (bSave && GConfig)
	{
		GConfig->SetString(LanguageSection, TEXT("Language"), *Language, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}
	// Already walking: the kin changes language from her next sentence on.
	if (bConnected && IsPlayer() && IsLive())
	{
		Send(FString::Printf(TEXT("{\"t\":\"config\",\"lang\":\"%s\"}"), *Language));
	}
	UE_LOG(LogForest, Log, TEXT("Language: %s"), *Language);
	OnStateChanged.Broadcast();
}

void UForestLink::UseSavedLanguage(const FString& Default)
{
	FString Saved;
	const bool bHave = GConfig && GConfig->GetString(LanguageSection, TEXT("Language"), Saved, GGameUserSettingsIni) && (Saved == TEXT("en") || Saved == TEXT("zh"));
	SetLanguage(bHave ? Saved : Default, false);
}

void UForestLink::SendHold(bool bOn)
{
	UE_LOG(LogForest, Log, TEXT("%s"), bOn ? TEXT("Asking the forest to wait") : TEXT("Letting the forest go on"));
	Send(bOn ? TEXT("{\"t\":\"hold\",\"on\":true}") : TEXT("{\"t\":\"hold\",\"on\":false}"));
}

void UForestLink::Dispatch(const FString& Text)
{
	TSharedPtr<FJsonObject> Msg;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
	if (!FJsonSerializer::Deserialize(Reader, Msg) || !Msg.IsValid())
	{
		UE_LOG(LogForest, Warning, TEXT("Unreadable message (%d chars)"), Text.Len());
		return;
	}

	const FString Type = Str(Msg, TEXT("t"));

	if (Type == TEXT("diff"))
	{
		Gen = FMath::RoundToInt32(Num(Msg, TEXT("gen"), Gen));
		TArray<FIntPoint> Deaths;
		for (const TSharedPtr<FJsonValue>& Value : List(Msg, TEXT("deaths")))
		{
			const TArray<TSharedPtr<FJsonValue>>* Pair = nullptr;
			if (Value.IsValid() && Value->TryGetArray(Pair) && Pair && Pair->Num() >= 2)
			{
				Deaths.Emplace(FMath::RoundToInt32((*Pair)[0]->AsNumber()), FMath::RoundToInt32((*Pair)[1]->AsNumber()));
			}
		}
		TArray<FForestCell> Births;
		ReadCells(Msg, TEXT("births"), Births);
		UE_LOG(LogForest, Verbose, TEXT("diff gen %d (%s): -%d +%d"), Gen, *Str(Msg, TEXT("cause")), Deaths.Num(), Births.Num());
		OnDiff.Broadcast(Gen, Deaths, Births);
	}
	else if (Type == TEXT("space"))
	{
		ReadSpace(Msg, Space);
		OnSpace.Broadcast(Space);
	}
	else if (Type == TEXT("mind"))
	{
		FForestMind Mind;
		Mind.Gen = FMath::RoundToInt32(Num(Msg, TEXT("gen"), Gen));
		Mind.P = Num(Msg, TEXT("P"));
		Mind.A = Num(Msg, TEXT("A"));
		Mind.D = Num(Msg, TEXT("D"));
		Mind.Danger = Num(Msg, TEXT("danger"));
		Mind.Mode = Str(Msg, TEXT("mode"));
		Mind.Nodes = FMath::RoundToInt32(Num(Msg, TEXT("nodes")));
		Gen = Mind.Gen;
		OnMind.Broadcast(Mind);
	}
	else if (Type == TEXT("door"))
	{
		FForestDoor Door;
		ReadDoor(Msg, Door);
		UE_LOG(LogForest, Verbose, TEXT("door (%.2f, %.2f) m=%.2f%s"), Door.X, Door.Y, Door.M, Door.bJumped ? TEXT(" jumped") : TEXT(""));
		OnDoor.Broadcast(Door);
	}
	else if (Type == TEXT("player"))
	{
		FForestPlayerPose Pose;
		ReadPose(Msg, Pose);
		OnPlayer.Broadcast(Pose);
	}
	else if (Type == TEXT("hello"))
	{
		Role = Str(Msg, TEXT("role"));
		Mode = Str(Msg, TEXT("mode"));
		bEnded = false;
		UE_LOG(LogForest, Log, TEXT("hello: protocol %d, mode %s, role %s %s"),
			FMath::RoundToInt32(Num(Msg, TEXT("protocol"))), *Mode, *Role, *Str(Msg, TEXT("file")));
		if ((Language == TEXT("en") || Language == TEXT("zh")) && IsPlayer() && IsLive())
		{
			Send(FString::Printf(TEXT("{\"t\":\"config\",\"lang\":\"%s\"}"), *Language));
		}
		OnStateChanged.Broadcast();
	}
	else if (Type == TEXT("snapshot"))
	{
		FForestSnapshot Snapshot;
		Snapshot.Gen = FMath::RoundToInt32(Num(Msg, TEXT("gen")));
		ReadCells(Msg, TEXT("cells"), Snapshot.Cells);
		ReadSpace(Child(Msg, TEXT("space")), Snapshot.Space);
		ReadDoor(Child(Msg, TEXT("door")), Snapshot.Door);
		ReadOver(Child(Msg, TEXT("over")), Snapshot.Over);
		ReadPose(Child(Msg, TEXT("player")), Snapshot.Player);
		for (const TSharedPtr<FJsonValue>& Value : List(Msg, TEXT("species")))
		{
			const TSharedPtr<FJsonObject>* Species = nullptr;
			if (Value.IsValid() && Value->TryGetObject(Species) && Species)
			{
				Snapshot.SpeciesHue.Add(FMath::RoundToInt32(Num(*Species, TEXT("id"))), SpeciesHue(*Species));
			}
		}

		Gen = Snapshot.Gen;
		Space = Snapshot.Space;
		bOver = Snapshot.Over.bValid;
		bBlock = Flag(Child(Msg, TEXT("config")), TEXT("block"), true);
		UE_LOG(LogForest, Log, TEXT("snapshot: gen %d, %d cells, %d species, door m=%.2f%s"),
			Snapshot.Gen, Snapshot.Cells.Num(), Snapshot.SpeciesHue.Num(), Snapshot.Door.M, bOver ? TEXT(", already over") : TEXT(""));
		OnSnapshot.Broadcast(Snapshot);
	}
	else if (Type == TEXT("over"))
	{
		FForestOver Over;
		ReadOver(Msg, Over);
		bOver = true;
		UE_LOG(LogForest, Log, TEXT("over: %s at gen %d after %d s"), *Over.Reason, Over.Gen, Over.Seconds);
		OnOver.Broadcast(Over);
	}
	else if (Type == TEXT("epilogue"))
	{
		TArray<FString> Lines;
		for (const TSharedPtr<FJsonValue>& Value : List(Msg, TEXT("lines")))
		{
			FString Line;
			if (Value.IsValid() && Value->TryGetString(Line) && !Line.IsEmpty())
			{
				Lines.Add(Line);
			}
		}
		UE_LOG(LogForest, Log, TEXT("epilogue: %d lines"), Lines.Num());
		OnEpilogue.Broadcast(Lines);
	}
	else if (Type == TEXT("species"))
	{
		OnSpecies.Broadcast(FMath::RoundToInt32(Num(Msg, TEXT("id"))), SpeciesHue(Msg));
	}
	else if (Type == TEXT("forget"))
	{
		OnForget.Broadcast(FMath::RoundToInt32(Num(Msg, TEXT("id"))));
	}
	else if (Type == TEXT("config"))
	{
		bBlock = Flag(Child(Msg, TEXT("config")), TEXT("block"), bBlock);
	}
	else if (Type == TEXT("end"))
	{
		UE_LOG(LogForest, Log, TEXT("The replay has ended"));
		bEnded = true;
		OnStateChanged.Broadcast();
	}
	else if (Type == TEXT("plant") || Type == TEXT("forage") || Type == TEXT("rescue") || Type == TEXT("answer"))
	{
		if (Type == TEXT("plant"))
		{
			const TSharedPtr<FJsonObject> Seed = Child(Msg, TEXT("seed"));
			UE_LOG(LogForest, Log, TEXT("plant by %s at (%d, %d) %s"), *Str(Seed, TEXT("who")),
				FMath::RoundToInt32(Num(Seed, TEXT("x"))), FMath::RoundToInt32(Num(Seed, TEXT("y"))), *Str(Seed, TEXT("text")));
		}
		OnEvent.Broadcast(Type, Msg.ToSharedRef());
	}
	// "law" (debug only) and anything unknown are ignored on purpose.
}
