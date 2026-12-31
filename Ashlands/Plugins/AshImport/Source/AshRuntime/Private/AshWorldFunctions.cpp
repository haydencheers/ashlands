#include "AshWorldFunctions.h"
#include "AshWorld.h"
#include "AshMoving.h"
#include "AshCompanions.h"
#include "AshServices.h"

#include "AshCells.h"
#include "AshHandy.h"
#include "AshCombat.h"
#include "AshFigure.h"
#include "AshCombatComponent.h"
#include "AshDoors.h"
#include "AshInventory.h"
#include "AshMagic.h"
#include "AshPlayer.h"
#include "AshReference.h"
#include "AshStray.h"
#include "AshScripts.h"
#include "AshSky.h"
#include "AshUnits.h"
#include "AshWanderComponent.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

#include "ash/esm/WorldDatabase.h"
#include "ash/magic/Magic.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshWorldFn, Log, All);

namespace
{
FString WfUtf8(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }
std::string WfStr(const FString& S) { return std::string(TCHAR_TO_UTF8(*S)); }
constexpr float kScale = AshConvert::DefaultUnitScale;

// Original units (y north) and Unreal (cm, y mirrored).
FVector ToUnreal(const FVector& V) { return FVector(V.X, -V.Y, V.Z) * kScale; }
FVector ToOriginal(const FVector& V) { return FVector(V.X, -V.Y, V.Z) / kScale; }
}  // namespace

bool AshWorldFunction(UAshScriptSubsystem& Scripts, const FString& Name, UAshReferenceComponent* Self, bool bPlayer,
	std::span<const ash::script::Value> Args, double& Out)
{
	UGameInstance* GI = Scripts.GetGameInstance();
	UWorld* W = GI ? GI->GetWorld() : nullptr;
	const ash::esm::WorldDatabase* Db = Scripts.World();
	UAshReferenceState* State = GI ? GI->GetSubsystem<UAshReferenceState>() : nullptr;
	APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	APawn* Player = PC ? PC->GetPawn() : nullptr;
	if (!W || !Db || !State) return false;
	Out = 0;

	const auto Is = [&Name](const TCHAR* N) { return Name.Equals(N, ESearchCase::IgnoreCase); };
	const auto Text = [&Args](size_t I) { return I < Args.size() && Args[I].isString ? WfUtf8(std::string(Args[I].text)) : FString(); };
	const auto Num = [&Args](size_t I) { return I < Args.size() && !Args[I].isString ? double(Args[I].number) : 0.0; };
	AActor* Me = bPlayer ? static_cast<AActor*>(Player) : Self ? Self->GetOwner() : nullptr;

	// Moves the reference (or the player) to a point of a cell. Z is the floor, in original units.
	const auto MoveTo = [&](const FString& Cell, const FVector& At, double Rot)
	{
		// The player's rotations are written in minutes of arc, others in degrees.
		const float Yaw = float(FMath::DegreesToRadians(FMath::Abs(Rot) > 360.0 ? Rot / 60.0 : Rot));
		const bool bOutdoors = Cell.IsEmpty() || !Db->findInterior(WfStr(Cell));
		if (bPlayer)
		{
			UAshTravelSubsystem* Travel = GI->GetSubsystem<UAshTravelSubsystem>();
			if (!Travel || !PC || !Player) return;
			ash::esm::DoorDestination To;
			To.pos = {float(At.X), float(At.Y), float(At.Z)};
			To.rot = {0.f, 0.f, Yaw};
			// Within the place the player is already in: just step there.
			const FString Inside = FAshCellBuilder::InteriorName(W);
			if (bOutdoors ? Inside.IsEmpty() && FAshCellBuilder::IsExteriorUrl(W) && FVector::Dist2D(Player->GetActorLocation(), ToUnreal(At)) < 4000.f
				: Inside.Equals(Cell, ESearchCase::IgnoreCase))
			{
				const FTransform There = FAshCellBuilder::DoorArrival(To);
				Player->SetActorLocation(There.GetLocation(), false, nullptr, ETeleportType::TeleportPhysics);
				// Arriving does not carry on the fall one left from.
				if (ACharacter* Body = ::Cast<ACharacter>(Player))
				{
					Body->GetCharacterMovement()->StopMovementImmediately();
					// The point may hang over the floor, as in the opening: someone who stands still is not asked again what they
					// stand on, and hung there until they could walk (D110).
					const float Half = Body->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
					FCollisionQueryParams Q(NAME_None, false, Body);
					FHitResult Floor;
					const FVector At0 = There.GetLocation();
					if (W->SweepSingleByChannel(Floor, At0 - FVector(0, 0, 60), At0 - FVector(0, 0, 600), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(20.f), Q) && !Floor.bStartPenetrating)
						Body->SetActorLocation(FVector(At0.X, At0.Y, Floor.ImpactPoint.Z + Half + 2.f), false, nullptr, ETeleportType::TeleportPhysics);
					Body->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
				}
				PC->SetControlRotation(There.Rotator());
				return;
			}
			const FString Map = bOutdoors ? FAshCellBuilder::ExteriorMap() : FAshCellBuilder::InteriorMap(Cell);
			Travel->Journey(PC, Map, FAshCellBuilder::DoorArrival(To), bOutdoors ? TEXT("outdoors") : *Cell);
			return;
		}
		if (!Self) return;
		const FString Key = Self->Key();
		FAshPlacement P;
		if (const FAshPlacement* Before = State->Moved.Find(Key)) P = *Before;
		else
		{
			P.BaseId = Self->BaseId.ToString();
			P.Origin = Self->Cell;
			P.RefNum = Self->RefNum;
		}
		const FString Was = P.Cell.IsEmpty() ? Self->Cell : P.Cell;
		P.Cell = bOutdoors ? FAshCellBuilder::CellLabel(W, At, true) : Cell;
		P.Position = At;
		P.Yaw = Yaw;
		State->Moved.Add(Key, P);
		AshStray::Forget(*State, Key);
		const FString Here = FAshCellBuilder::InteriorName(W);
		const bool bHere = bOutdoors ? Here.IsEmpty() : Here.Equals(Cell, ESearchCase::IgnoreCase);
		if (bHere && Me)
		{
			Me->SetActorLocationAndRotation(ToUnreal(At), FRotator(0.f, FMath::RadiansToDegrees(Yaw), 0.f), false, nullptr, ETeleportType::TeleportPhysics);
			Self->PutAt = Me->GetActorTransform();
			if (bOutdoors && !Was.Equals(P.Cell, ESearchCase::IgnoreCase)) AAshWorldStreamer::Crossed(Me, true);
			if (UAshWanderComponent* Wc = Me->FindComponentByClass<UAshWanderComponent>()) Wc->Resume();
		}
		else if (Me) Me->Destroy();  // it is somewhere else now
		else if (bHere) FAshCellBuilder::Spawn(W, Key, P);  // brought here from elsewhere
		UE_LOG(LogAshWorldFn, Display, TEXT("Moved %s to %s"), *P.BaseId, *P.Cell);
	};

	// Makes a reference of a record at a point.
	const auto Make = [&](const FString& Base, const FString& Cell, const FVector& At, double Yaw)
	{
		if (!Db->findBase(WfStr(Base))) return FString();
		FAshPlacement P;
		P.BaseId = Base.ToLower();
		P.Cell = Cell;
		P.Origin = TEXT("made");
		P.RefNum = State->NextRefNum++;
		P.Position = At;
		P.Yaw = float(Yaw);
		const FString Key = FString::Printf(TEXT("%s#%d#%s"), *P.Origin, P.RefNum, *P.BaseId);
		State->Moved.Add(Key, P);
		FAshCellBuilder::Spawn(W, Key, P);
		UE_LOG(LogAshWorldFn, Display, TEXT("Placed %s in %s"), *P.BaseId, *P.Cell);
		return Key;
	};

	// The place comes last. Bloodmoon's ColonySeler names it first, on every frame, and he stays where he stands all the same.
	if (Is(TEXT("PositionCell")) && Args.size() >= 5)
	{
		if (Args[4].isString) MoveTo(Text(4), FVector(Num(0), Num(1), Num(2)), Num(3));
		return true;
	}
	if (Is(TEXT("Position")) && Args.size() >= 4) { MoveTo(FString(), FVector(Num(0), Num(1), Num(2)), Num(3)); return true; }
	if ((Is(TEXT("PlaceAtPC")) || Is(TEXT("PlaceAtMe"))) && Args.size() >= 4)
	{
		const AActor* At = Is(TEXT("PlaceAtPC")) ? static_cast<AActor*>(Player) : Me;
		if (!At) return true;
		// Distance in original units; direction 0 ahead, 1 behind, 2 left, 3 right.
		const float Yaw = At == Player ? float(PC->GetControlRotation().Yaw) : float(At->GetActorRotation().Yaw) - 90.f;
		const int32 Way = int32(Num(3));
		const FVector Dir = FRotator(0.f, Yaw + (Way == 1 ? 180.f : Way == 2 ? -90.f : Way == 3 ? 90.f : 0.f), 0.f).Vector();
		for (int32 I = 0; I < FMath::Clamp(int32(Num(1)), 1, 20); ++I)
		{
			FVector Spot = At->GetActorLocation() + Dir * FMath::Max(60.0, Num(2) * kScale) + FRotator(0, Yaw + 90.f, 0).Vector() * (I * 60.f);
			FHitResult Hit;
			if (W->LineTraceSingleByChannel(Hit, Spot + FVector(0, 0, 100), Spot - FVector(0, 0, 500), ECC_Visibility)) Spot.Z = Hit.ImpactPoint.Z;
			Make(Text(0), FAshCellBuilder::CellLabel(W, ToOriginal(Spot), false), ToOriginal(Spot), 0);
		}
		return true;
	}
	if (Is(TEXT("PlaceItem")) && Args.size() >= 5)
	{
		const FVector At(Num(1), Num(2), Num(3));
		Make(Text(0), FAshCellBuilder::CellLabel(W, At, false), At, FMath::DegreesToRadians(Num(4)));
		return true;
	}
	if (Is(TEXT("PlaceItemCell")) && Args.size() >= 6)
	{
		Make(Text(0), Text(1), FVector(Num(2), Num(3), Num(4)), FMath::DegreesToRadians(Num(5)));
		return true;
	}
	if (Is(TEXT("SetDelete")))
	{
		if (Self)
		{
			if (Num(0) != 0) { State->Deleted.Add(Self->Key()); Self->SetDisabled(true); }
			else State->Deleted.Remove(Self->Key());
		}
		return true;
	}
	if (Is(TEXT("AIFollowCell")) && Args.size() >= 6)
	{
		// Following into the cell named: as AIFollow.
		if (UAshWanderComponent* Wc = Me ? Me->FindComponentByClass<UAshWanderComponent>() : nullptr)
			if (Text(0).Equals(TEXT("player"), ESearchCase::IgnoreCase)) { Wc->AiFollow(Player, float(Num(2)) * 120.f); AshCompanions::Ordered(Self, Player, false, FVector::ZeroVector); }
		return true;
	}
	const int32 Axis = Args.size() && Text(0).Equals(TEXT("x"), ESearchCase::IgnoreCase) ? 0 : Args.size() && Text(0).Equals(TEXT("y"), ESearchCase::IgnoreCase) ? 1 : 2;
	UAshReferenceComponent* Thing = Me && !bPlayer && !Me->FindComponentByClass<UAshCombatComponent>() ? Me->FindComponentByClass<UAshReferenceComponent>() : nullptr;
	if (Thing && (Is(TEXT("SetAngle")) && Args.size() >= 2))
	{
		Thing->Angles[Axis] = Num(1);
		const std::array<float, 3> Rad{float(FMath::DegreesToRadians(Thing->Angles.X)), float(FMath::DegreesToRadians(Thing->Angles.Y)), float(FMath::DegreesToRadians(Thing->Angles.Z))};
		if (USceneComponent* Root = Me->GetRootComponent()) Root->SetMobility(EComponentMobility::Movable);
		Me->SetActorRotation(AshConvert::Rotation(ash::esm::refRotationMatrix(Rad)));
		State->Posed.Add(Thing->Key(), Me->GetActorTransform());
		State->PosedAngles.Add(Thing->Key(), Thing->Angles);
		return true;
	}
	if (Thing && (Is(TEXT("GetAngle")) || Is(TEXT("GetStartingAngle"))))
	{
		Out = FRotator::ClampAxis((Is(TEXT("GetAngle")) ? Thing->Angles : Thing->StartAngles)[Axis]);
		return true;
	}
	if (Is(TEXT("SetAngle")) && Args.size() >= 2)
	{
		if (Me && Text(0).Equals(TEXT("z"), ESearchCase::IgnoreCase))
		{
			if (bPlayer) PC->SetControlRotation(FRotator(PC->GetControlRotation().Pitch, Num(1) - 90.0, 0.0));
			else Me->SetActorRotation(FRotator(0.f, float(Num(1)), 0.f));
		}
		else if (bPlayer && PC && Axis == 0) PC->SetControlRotation(FRotator(-Num(1), PC->GetControlRotation().Yaw, 0.0));  // x: down is more
		return true;
	}
	if (Is(TEXT("GetAngle")) || Is(TEXT("GetStartingAngle")))
	{
		if (Me && Text(0).Equals(TEXT("z"), ESearchCase::IgnoreCase))
			Out = FRotator::ClampAxis(bPlayer ? PC->GetControlRotation().Yaw + 90.0 : Me->GetActorRotation().Yaw);
		else if (bPlayer && PC && Axis == 0) Out = -FRotator::NormalizeAxis(PC->GetControlRotation().Pitch);  // others stand upright
		return true;
	}
	if (Is(TEXT("SetScale")))
	{
		if (Self) { State->Scale.Add(Self->Key(), float(Num(0))); if (Me) Me->SetActorScale3D(FVector(FMath::Max(0.1, Num(0)))); }
		return true;
	}
	if (Is(TEXT("PlayGroup")) || Is(TEXT("LoopGroup")))
	{
		// The idle groups of people, and the clips of levers and machines.
		const FString Group = Text(0).ToLower();
		const bool bLoop = Is(TEXT("LoopGroup"));
		const int32 Loops = bLoop ? int32(Num(1)) : 0;  // none: once, and it stays as it ends up (the ice wall on Solstheim, which stood up again)
		if (Self) UAshMovingComponent::Play(*State, *Self, Group, int32(Num(bLoop ? 2 : 1)), Loops > 0 ? Loops : -1);
		if (UAshFigureComponent* Figure = Me ? Me->FindComponentByClass<UAshFigureComponent>() : nullptr) Figure->PlayGroup(Group, int32(Num(bLoop ? 2 : 1)));
		if (UAshWanderComponent* Wc = Me ? Me->FindComponentByClass<UAshWanderComponent>() : nullptr)
			if (Group.StartsWith(TEXT("idle"))) Wc->PlayIdle(FCString::Atoi(*Group.RightChop(4)));
		return true;
	}
	if (Is(TEXT("GetCommonDisease")) || Is(TEXT("GetBlightDisease")))
	{
		const UAshMagicSubsystem* Mg = GI->GetSubsystem<UAshMagicSubsystem>();
		const int32 Kind = Is(TEXT("GetCommonDisease")) ? ash::magic::kDisease : ash::magic::kBlight;
		const UAshScriptSubsystem* Sc = GI->GetSubsystem<UAshScriptSubsystem>();
		const UAshReferenceComponent* Of = Me ? Me->FindComponentByClass<UAshReferenceComponent>() : nullptr;
		const TArray<FString> Has = bPlayer ? (Mg ? Mg->KnownSpells() : TArray<FString>()) : (Sc ? Sc->ActorSpells(Of) : TArray<FString>());
		for (const FString& Id : Has)
			if (const ash::esm::SpellData* Sp = Db->findSpell(WfStr(Id)); Sp && Sp->type == Kind) Out = 1;
		return true;
	}
	if (Is(TEXT("ExplodeSpell")))
	{
		if (UAshMagicSubsystem* Mg = GI->GetSubsystem<UAshMagicSubsystem>(); Mg && Me) Mg->ScriptBurst(Me, Text(0));
		return true;
	}
	if (Is(TEXT("HurtStandingActor")) || Is(TEXT("HurtCollidingActor")))
	{
		UAshCombatSubsystem* Cb = GI->GetSubsystem<UAshCombatSubsystem>();
		// On it or in it, anywhere across it: a sheet of lava is many metres wide.
		if (!Me) return true;
		const FBox Box = Me->GetComponentsBoundingBox(true).ExpandBy(FVector(0, 0, 40));
		// Only lava uses these in the masters, so it is fire (I): resisting fire spares.
		const UAshMagicSubsystem* Mg = GI->GetSubsystem<UAshMagicSubsystem>();
		auto Burn = [&](const UAshReferenceComponent* Who)
		{
			namespace fx = ash::magic::fx;
			const float Share = Mg ? 1.f + (Mg->Total(fx::WeaknessFire, Who) - Mg->Total(fx::ResistFire, Who) - Mg->Total(fx::FireShield, Who)) / 100.f : 1.f;
			return float(Num(0)) * W->GetDeltaSeconds() * FMath::Clamp(Share, 0.f, 2.f);
		};
		// Standing on its collision (which lies above the surface drawn), or wading in it.
		auto StandsIn = [&](AActor* Who)
		{
			// Blades and spikes hurt where they are, not anywhere within their whole frame.
			if (const UAshMovingComponent* Blades = Me->FindComponentByClass<UAshMovingComponent>()) return Blades->Touches(*Who);
			// Its own square, however it is turned, and the feet: the upright box about a turned sheet reaches far over its shore and its neighbour.
			const FVector Middle = Who->GetActorLocation(), Feet = Middle - FVector(0, 0, Who->GetSimpleCollisionHalfHeight());
			if (const UStaticMeshComponent* Sheet = Cast<UStaticMeshComponent>(Me->GetRootComponent()); Sheet && Sheet->GetStaticMesh())
			{
				const FBox Own = Sheet->GetStaticMesh()->GetBoundingBox();
				const FVector In = Sheet->GetComponentTransform().InverseTransformPosition(Feet), Head = Sheet->GetComponentTransform().InverseTransformPosition(Middle * 2.0 - Feet);
				if (In.X > Own.Min.X && In.X < Own.Max.X && In.Y > Own.Min.Y && In.Y < Own.Max.Y && In.Z < Own.Max.Z + 20.0 && Head.Z > Own.Min.Z) return true;
			}
			else if (Box.Intersect(Who->GetComponentsBoundingBox(false))) return true;
			FHitResult Under;
			const FVector At = Who->GetActorLocation();
			const FCollisionQueryParams Query(NAME_None, true, Who);
			return W->LineTraceSingleByChannel(Under, At, At - FVector(0, 0, 160.f), ECC_Visibility, Query) && Under.GetActor() == Me;
		};
		// One stands on one thing at a time: where two sheets of lava met, each burnt for itself, and killed twice as fast (the owner, 31 December).
		static uint64 Moment = 0;
		static TSet<const AActor*> Burnt;
		if (Moment != GFrameCounter) { Moment = GFrameCounter; Burnt.Reset(); }
		const auto Once = [&](const AActor* Who) { bool bAlready = false; Burnt.Add(Who, &bAlready); return !bAlready; };
		if (Cb && Player && StandsIn(Player) && Once(Player)) Cb->HurtPlayer(Burn(nullptr));
		// Anyone else standing in it is burnt too.
		for (UAshCombatComponent* C : UAshCombatComponent::All(W))
			if (C->GetOwner() != Me && !C->IsDead() && Box.IsInside(C->GetOwner()->GetActorLocation()) && Once(C->GetOwner()))
				C->TakeHit(nullptr, Burn(C->GetOwner()->FindComponentByClass<UAshReferenceComponent>()), 0.f, false);
		return true;
	}
	if (Is(TEXT("GetLOS")) || Is(TEXT("GetLineOfSight")))
	{
		AActor* Other = Player;
		if (!Text(0).Equals(TEXT("player"), ESearchCase::IgnoreCase))
			if (const UAshReferenceSubsystem* Reg = UAshReferenceSubsystem::Get(W))
				for (UAshReferenceComponent* C : Reg->Find(FName(*Text(0).ToLower()))) Other = C->GetOwner();
		if (Me && Other)
		{
			FHitResult Hit;
			FCollisionQueryParams Q(SCENE_QUERY_STAT(AshScriptSight), false, Me);
			Q.AddIgnoredActor(Other);
			Out = W->LineTraceSingleByChannel(Hit, Me->GetActorLocation() + FVector(0, 0, 130), Other->GetActorLocation() + FVector(0, 0, 40), ECC_Visibility, Q) ? 0 : 1;
		}
		return true;
	}
	if (Is(TEXT("GetInterior"))) { Out = FAshCellBuilder::InteriorName(W).IsEmpty() ? 0 : 1; return true; }
	if (Is(TEXT("GetPCSleep"))) { Out = State->SleptFrame != 0 && GFrameCounter - State->SleptFrame < 3 ? 1 : 0; return true; }
	if (Is(TEXT("WakeUpPC")))
	{
		if (UAshServicesSubsystem* Sv = GI->GetSubsystem<UAshServicesSubsystem>()) Sv->Close();
		return true;
	}
	if (Is(TEXT("DisableTeleporting"))) { State->Forbidden.Add(TEXT("teleport")); return true; }
	if (Is(TEXT("EnableTeleporting"))) { State->Forbidden.Remove(TEXT("teleport")); return true; }
	if (Is(TEXT("DisableLevitation"))) { State->Forbidden.Add(TEXT("levitate")); return true; }
	if (Is(TEXT("EnableLevitation"))) { State->Forbidden.Remove(TEXT("levitate")); return true; }
	if (Is(TEXT("FadeTo")))  // a share of darkness, 0 to 100, and how long it takes
	{
		if (PC && PC->PlayerCameraManager)
		{
			const float To = FMath::Clamp(float(Num(0)) / 100.f, 0.f, 1.f);
			PC->PlayerCameraManager->StartCameraFade(PC->PlayerCameraManager->FadeAmount, To, FMath::Max(0.05f, float(Num(1))), FLinearColor::Black, false, To > 0.f);
		}
		return true;
	}
	if (Is(TEXT("CenterOnCell")) || Is(TEXT("COC")))  // into a room, by whichever door leads there, or to a place on the land by its name
	{
		UAshTravelSubsystem* Travel = GI->GetSubsystem<UAshTravelSubsystem>();
		FTransform Door;
		if (!Travel || !PC || !PC->GetPawn()) return true;
		if (Db->findInterior(WfStr(Text(0))))
		{
			if (FAshCellBuilder::ArrivalInto(Text(0), Door)) Travel->Journey(PC, FAshCellBuilder::InteriorMap(Text(0)), Door, Text(0));
			else FAshCellBuilder::OpenMap(W, FAshCellBuilder::InteriorMap(Text(0)));
			return true;
		}
		for (const auto& [Grid, Cell] : Db->exteriors())
			if (FString(UTF8_TO_TCHAR(Cell.header.name.c_str())).Equals(Text(0), ESearchCase::IgnoreCase))
			{
				ash::esm::DoorDestination To;
				To.pos = {(Grid.first + 0.5f) * 8192.f, (Grid.second + 0.5f) * 8192.f, 600.f};
				Travel->Journey(PC, FAshCellBuilder::ExteriorMap(), FAshCellBuilder::DoorArrival(To), Text(0));
				break;
			}
		return true;
	}
	if (Is(TEXT("FixMe")))  // out of where one is stuck: a step up
	{
		if (Player) Player->SetActorLocation(Player->GetActorLocation() + FVector(0, 0, 130.0), false, nullptr, ETeleportType::TeleportPhysics);
		return true;
	}
	if (Is(TEXT("ToggleMenus"))) { AshHandy::ToggleDisplay(GI); return true; }
	if (Is(TEXT("MenuTest"))) return true;  // opens the original's windows by number, which are not ours
	if (Is(TEXT("FadeIn")) || Is(TEXT("FadeOut")))
	{
		const bool bOut = Is(TEXT("FadeOut"));
		if (PC && PC->PlayerCameraManager) PC->PlayerCameraManager->StartCameraFade(bOut ? 0.f : 1.f, bOut ? 1.f : 0.f, FMath::Max(0.1f, float(Num(0))), FLinearColor::Black, false, bOut);
		return true;
	}
	if (Is(TEXT("ChangeWeather")) || Is(TEXT("GetCurrentWeather")))
	{
		TActorIterator<AAshSky> Sky(W);
		const bool bHere = Sky && Sky->Regions.IsValidIndex(Sky->GetRegion()) && Sky->Regions[Sky->GetRegion()].Name.Equals(Text(0), ESearchCase::IgnoreCase);
		if (Is(TEXT("GetCurrentWeather")))
		{
			const UAshClockSubsystem* Clock = GI->GetSubsystem<UAshClockSubsystem>();
			Out = Sky ? Sky->GetWeather() : Clock ? FMath::Max(0, Clock->SavedCurrent) : 0;  // in a room: as it was outside
		}
		else if (bHere) Sky->ForceWeather(int32(Num(1)), false);
		else if (UAshReferenceState* Kept = GI->GetSubsystem<UAshReferenceState>()) Kept->WeatherToCome.Add(Text(0).ToLower(), int32(Num(1)));  // waits for the player
		return true;
	}
	if (Is(TEXT("HasSoulGem")) || Is(TEXT("RemoveSoulGem")))
	{
		UAshInventorySubsystem* Inv = GI->GetSubsystem<UAshInventorySubsystem>();
		if (!Inv || (!Self && !bPlayer)) return true;
		ash::items::Inventory& Items = Inv->InventoryOf(bPlayer ? nullptr : Self);
		Out = (Is(TEXT("HasSoulGem")) ? Items.hasSoul(WfStr(Text(0))) : Items.removeSoul(WfStr(Text(0)))) ? 1 : 0;
		return true;
	}
	if (Is(TEXT("Drop")) && Args.size() >= 2)
	{
		UAshInventorySubsystem* Inv = GI->GetSubsystem<UAshInventorySubsystem>();
		if (!Inv || !Me || (!Self && !bPlayer)) return true;
		// At most twenty at once, and only what is placed leaves the inventory.
		ash::items::Inventory& Of = Inv->InventoryOf(bPlayer ? nullptr : Self);
		const FVector Feet = ToOriginal(Me->GetActorLocation() - FVector(0, 0, bPlayer ? 90 : 0) + Me->GetActorForwardVector() * 40.f);
		for (int32 I = FMath::Clamp(int32(Num(1)), 0, 20); I > 0; --I)
		{
			// What the player lays down keeps what its script knows, and hears of it (OnPCDrop).
			ash::script::Locals* Had = bPlayer ? Scripts.CarriedLocals(Inv->Held(Text(0))) : nullptr;
			TOptional<ash::script::Locals> Kept;
			if (Had) Kept = *Had;
			const FString One = Inv->TakeOut(Of, Text(0));  // with its wear and what is in it
			if (One.IsEmpty()) break;
			const FString Key = Make(One, FAshCellBuilder::CellLabel(W, Feet, false), Feet, 0);
			const UAshReferenceSubsystem* Reg = Kept ? UAshReferenceSubsystem::Get(W) : nullptr;
			if (!Reg) continue;
			for (UAshReferenceComponent* Lying : Reg->Find(FName(*One)))
				if (Lying->Key().Equals(Key, ESearchCase::IgnoreCase))
					if (ash::script::Locals* L = Scripts.LocalsFor(Lying))
					{
						*L = *Kept;
						if (ash::script::LocalSlot Slot; L->find("onpcdrop", Slot)) L->set(Slot, 1);
					}
		}
		return true;
	}
	if (Is(TEXT("Face")) && Args.size() >= 2)
	{
		if (Me && !bPlayer)
		{
			const FVector To = ToUnreal(FVector(Num(0), Num(1), 0)) - Me->GetActorLocation();
			Me->SetActorRotation(FRotator(0.f, To.Rotation().Yaw + 90.f, 0.f));  // the mesh faces the actor's +y
		}
		return true;
	}
	if (Is(TEXT("HitOnMe")))
	{
		const UAshCombatSubsystem* Cb = UAshCombatSubsystem::Get(W);
		Out = Cb && Self && Cb->HitThisFrame(Self->Key(), Text(0)) ? 1 : 0;
		return true;
	}
	if (Is(TEXT("ModFactionReaction")) && Args.size() >= 3)
	{
		State->Reactions.FindOrAdd((Text(0) + TEXT("|") + Text(1)).ToLower()) += int32(Num(2));
		return true;
	}
	if (Is(TEXT("ModRegion")) && Args.size() >= 9)
	{
		// Clear, cloudy, foggy, overcast, rain, thunder, ash, blight and, with Bloodmoon, snow and blizzard.
		TArray<uint8> Chances;
		for (size_t I = 1; I < Args.size() && I <= 10; ++I) Chances.Add(uint8(FMath::Clamp(int32(Num(I)), 0, 100)));
		while (Chances.Num() < 10) Chances.Add(0);
		State->RegionChances.Add(Text(0).ToLower(), Chances);
		TActorIterator<AAshSky> Sky(W);
		if (Sky && Sky->Regions.IsValidIndex(Sky->GetRegion()) && Sky->Regions[Sky->GetRegion()].Name.Equals(Text(0), ESearchCase::IgnoreCase))
			Sky->WeatherChances = Chances;
		return true;
	}
	if (Is(TEXT("GetPCSneaking")))
	{
		const UAshCombatSubsystem* Cb = UAshCombatSubsystem::Get(W);
		Out = Cb && Cb->bSneaking ? 1 : 0;
		return true;
	}
	if (Is(TEXT("GetDetected")))  // does this one notice whoever is named (in practice the player)
	{
		const UAshCombatSubsystem* Cb = UAshCombatSubsystem::Get(W);
		if (Text(0).IsEmpty() || Text(0).Equals(TEXT("player"), ESearchCase::IgnoreCase)) { Out = Cb && Self && Cb->Notices(Self->GetOwner()) ? 1 : 0; return true; }
		// Somebody else: seen from as near as a foe is (B-083).
		const UAshCombatComponent* Eyes = Me ? Me->FindComponentByClass<UAshCombatComponent>() : nullptr;
		const UAshReferenceSubsystem* Reg = Eyes ? UAshReferenceSubsystem::Get(W) : nullptr;
		if (Reg)
			for (const UAshReferenceComponent* C : Reg->Find(FName(*Text(0).ToLower())))
				if (!C->IsDisabled() && FVector::Dist(C->GetOwner()->GetActorLocation(), Me->GetActorLocation()) < Eyes->SightRange && Eyes->CanSee(C->GetOwner())) Out = 1;
		return true;
	}
	// Touching: the player, or anyone, on or against this thing.
	if (Is(TEXT("GetCollidingPC")) || Is(TEXT("GetStandingActor")) || Is(TEXT("GetCollidingActor")))
	{
		if (!Me) return true;
		const FBox Box = Me->GetComponentsBoundingBox(true).ExpandBy(FVector(20, 20, 40));
		const bool bAnyone = !Is(TEXT("GetCollidingPC"));
		if (Player && Box.Intersect(Player->GetComponentsBoundingBox())) Out = 1;
		for (TActorIterator<APawn> It(W); bAnyone && Out == 0 && It; ++It)
			if (*It != Me && !It->IsHidden() && Box.Intersect(It->GetComponentsBoundingBox())) Out = 1;
		return true;
	}
	if (Is(TEXT("GetWeaponType")))  // of the weapon in the hand of the one asked about; -1 bare handed
	{
		const UAshInventorySubsystem* Inv = GI->GetSubsystem<UAshInventorySubsystem>();
		UAshCombatComponent* Arms = Me && !bPlayer ? Me->FindComponentByClass<UAshCombatComponent>() : nullptr;
		const FString Held = Arms ? Arms->WeaponId() : bPlayer && Inv ? Inv->EquippedWeapon() : FString();
		const ash::esm::BaseObject* B = !Held.IsEmpty() ? Db->findItem(WfStr(Held)) : nullptr;
		Out = B && B->weapon ? double(B->weapon->type) : -1.0;
		return true;
	}
	// The water of the place the player is in (scripts raise and drain it; not kept over a reload).
	if (Is(TEXT("GetWaterLevel")) || Is(TEXT("SetWaterLevel")) || Is(TEXT("ModWaterLevel")))
	{
		for (TActorIterator<AActor> It(W); It; ++It)
		{
			if (!It->ActorHasTag(TEXT("AshWater"))) continue;
			FVector At = It->GetActorLocation();
			if (Is(TEXT("GetWaterLevel"))) { Out = At.Z / kScale; return true; }
			At.Z = (Is(TEXT("ModWaterLevel")) ? At.Z / kScale + Num(0) : Num(0)) * kScale;
			if (const UAshScriptSubsystem* Here = W->GetGameInstance()->GetSubsystem<UAshScriptSubsystem>()) State->Water.Add(Here->CurrentCellName(), float(At.Z));
			if (USceneComponent* Root = It->GetRootComponent()) Root->SetMobility(EComponentMobility::Movable);
			It->SetActorLocation(At);
			if (AAshPlayerCharacter* Swimmer = Cast<AAshPlayerCharacter>(Player)) Swimmer->SetWaterLevel(float(At.Z));
		}
		return true;
	}
	if (Is(TEXT("ShowMap"))) { State->MapMarks.Add(Text(0)); return true; }  // kept for the map screen
	if (Is(TEXT("ClearInfoActor"))) return true;  // the journal does not list who said what
	return false;
}
