// The originals' pictures made larger, with bumps, and the stones of walls raised, on the player's own computer and ahead of time, from a page of the main
// menu (docs/enhancements.md). What is made lies in Saved/Enhanced and is shown in the place of the original, below any art pack; the game's own files stay
// as they are. Nothing is made while one plays.
#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"

#include <memory>

#include <vector>

#include "AshEnhance.generated.h"

class SAshListWindow;
class UMaterialInstanceDynamic;
class UNNEModelData;
struct FAshNets;
namespace ash::pack { struct PackMaterial; }
namespace ash::nif { struct MeshPart; }

UCLASS()
class ASHRUNTIME_API UAshEnhance : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	static UAshEnhance* Get(const UObject* WorldContext);
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	bool IsOn() const { return bOn; }
	void SetOn(bool b);
	int32 Times() const { return Larger; }   // 2 or 4
	void SetTimes(int32 N);
	void Make(bool b);                        // all that is not there yet; it stops when a game begins, and goes on from there another time
	void Anywhere() { bAnywhere = true; }     // from the console: while playing too (tests)
	void Remove();
	// Whether a picture (by its place in the data) is one to make larger: surfaces of the world, of the game or of a mod that is chosen for it.
	bool Wants(const FString& Picture);
	bool Has(const FString& Picture);         // it is made, and to be shown
	// This surface shows that picture: the larger one if there is one. bBumps: and the lie of its surface.
	void Follow(UMaterialInstanceDynamic* MI, const FString& Picture, bool bBumps);
	const ash::pack::PackMaterial* Ground(const FString& Picture);  // the same for the ground
	bool Raise(const FString& Model, std::vector<ash::nif::MeshPart>& Parts);  // its stones, if they were: Parts as Seen gives them
	static void Seen(const std::vector<ash::nif::MeshPart>& All, std::vector<ash::nif::MeshPart>& Out);  // the parts of a model that may be raised with one another
	// Whether pictures of this mod are made larger; those that bring land and things are unless told otherwise, those that only bring pictures are not.
	bool OfMod(const FString& Name) const;
	void SetMod(const FString& Name, bool b);

	struct FState { int32 Made = 0, Raised = 0, All = 0, Done = 0, Pictures = 0; bool bMaking = false; FString Trouble; double Seconds = 0; };
	FState State() const;
	// Tests: made, raised, making; times <picture>: how much wider what is shown is than the original; wants <picture>; bumps <picture>.
	float Ask(const FString& What, FString& Why);
	FString Say() const;                      // the same in words
	void Fill(const TSharedRef<SAshListWindow>& Window, TFunction<void()> Back);  // the page in the main menu

private:
	bool Tick(float);
	void ShowFor(UMaterialInstanceDynamic* MI, const FString& Picture, bool bBumps);
	FString FileFor(const FString& Thing) const;  // without its ending; empty: no such picture or model
	bool There(const FString& File);              // made whole
	void Begin(const FString& Thing);
	void Ended(const FString& Thing, int32 How, const FString& Why);
	void Refresh(TFunctionRef<void()> Change);    // what stands about shows what there is now
	bool OpenNets();
	FString Folder() const;

	bool bOn = false, bMaking = false, bAnywhere = false, bOpened = false, bPlain = false, bKnown = false;
	int32 Larger = 2, Busy = 0, BusyPictures = 0;
	TSet<FString> Made;                           // names of files that are there
	TMap<FString, bool> Wanted;
	TMap<FString, TArray<TPair<TWeakObjectPtr<UMaterialInstanceDynamic>, bool>>> Users;  // of a picture, and whether with bumps
	TMap<FString, std::shared_ptr<ash::pack::PackMaterial>> Grounds;
	TArray<TPair<std::string, FString>> Walls;    // the pictures of stones: plain name, and where their heights lie
	bool bWalls = false;
	TArray<FString> ToDo;                         // taken from the end
	double Started = 0;
	FState Count;
	TSharedPtr<FAshNets, ESPMode::ThreadSafe> Nets;
	UPROPERTY() TArray<TObjectPtr<UNNEModelData>> NetData;
	FTSTicker::FDelegateHandle Ticks;
	TWeakPtr<SAshListWindow> Page;
	TFunction<void()> PageBack;
	double Said = 0;
};
