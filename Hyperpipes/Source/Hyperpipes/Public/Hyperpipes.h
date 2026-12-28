#pragma once
#include "CoreMinimal.h"
#include "FGBuildCategory.h"
#include "FGBuildSubCategory.h"
#include "Configuration/ModConfiguration.h"
#include "FGRecipe.h"
#include "FGRemoteCallObject.h"
#include "FGSaveInterface.h"
#include "Subsystem/ModSubsystem.h"
#include "UI/FGInteractWidget.h"
#include "FGSchematic.h"
#include "Module/GameInstanceModule.h"
#include "Module/GameWorldModule.h"
#include "Online/PlayerInfoCache.h"
#include "Resources/FGBuildingDescriptor.h"
#include "Unlocks/FGUnlockRecipe.h"
#include "Settings/FGUserSettingCategory.h"
#include "Hyperpipes.generated.h"

/** Build menu entry; one Blueprint child per part (scripts/make-assets.py). Filled in at startup. */
/** Heading of the per-save settings (pause menu > Mod Savegame Settings). */
UCLASS()
class HYPERPIPES_API UHyperpipesSettingsCategory : public UFGUserSettingCategory
{
    GENERATED_BODY()
  public:
    UHyperpipesSettingsCategory() { mDisplayName = NSLOCTEXT("Hyperpipes", "SettingsCategory", "Hyperpipes"); }
};

UCLASS(Blueprintable)
class HYPERPIPES_API UHyperpipesDescriptor : public UFGBuildingDescriptor
{
    GENERATED_BODY()
  public:
    void Setup(UClass *Buildable, const UObject *VanillaDescriptor, const FText &Name, const FText &Description, int32 Order, UTexture2D *Icon);
    void SetDescription(const FText &Description) { mDescription = Description; }
    /** Into the shared Hyper tab, or back to the inline place Setup copied from the Mk.2 pipe. */
    void PlaceInMenu(bool InHyperTab);

  private:
    TSubclassOf<UFGCategory> InlineCategory;
};

/** The shared "Hyper" build menu tab (pause menu > Mods > Hyperpipes). Hyperbelt and Hyperspawner define the same tab; all
 *  three use the first one loaded (see HyperTab in Hyperpipes.cpp), so one tab holds whichever are installed. */
UCLASS()
class HYPERPIPES_API UHyperpipesHyperCategory : public UFGBuildCategory
{
    GENERATED_BODY()
  public:
    UHyperpipesHyperCategory();
};

/** Client-side preferences (pause menu > Mods): where the build menu shows Hyperpipes' parts. */
UCLASS()
class HYPERPIPES_API UHyperpipesConfig : public UModConfiguration
{
    GENERATED_BODY()
  public:
    UHyperpipesConfig();
};

/** The build menu's Hyperpipes section, just after the vanilla Pipelines one. */
UCLASS()
class HYPERPIPES_API UHyperpipesSubCategory : public UFGBuildSubCategory
{
    GENERATED_BODY()
  public:
    UHyperpipesSubCategory();
    /** Places our sections a hair after Vanilla's. */
    static void Follow(TSubclassOf<UFGCategory> Vanilla);
    /** Inline: just after the vanilla section (Follow). In the Hyper tab: after Hyperbelt's sections. */
    static void Place(bool InHyperTab);
};

/** The section after it: junctions, the pump, valves and buffers. */
UCLASS()
class HYPERPIPES_API UHyperpipesFittingsSubCategory : public UHyperpipesSubCategory
{
    GENERATED_BODY()
  public:
    UHyperpipesFittingsSubCategory();
};

UCLASS(Blueprintable)
class HYPERPIPES_API UHyperpipesRecipe : public UFGRecipe
{
    GENERATED_BODY()
  public:
    UHyperpipesRecipe();
    void Setup(TSubclassOf<UFGItemDescriptor> Descriptor, const TArray<FItemAmount> &Cost)
    {
        mProduct = {FItemAmount(Descriptor, 1)};
        mIngredients = Cost;
    }
};

UCLASS()
class HYPERPIPES_API UHyperpipesUnlock : public UFGUnlockRecipe
{
    GENERATED_BODY()
  public:
    void Add(TSubclassOf<UFGRecipe> Recipe) { mRecipes.AddUnique(Recipe); } // the game's AddRecipe is editor only
};

/** One MAM research per tier; Blueprint children are the nodes of ResearchTree_Hyperpipes (scripts/make-assets.py). */
UCLASS(Blueprintable)
class HYPERPIPES_API UHyperpipesSchematic : public UFGSchematic
{
    GENERATED_BODY()
  public:
    UHyperpipesSchematic();
    void Setup(const FText &Name, const FText &Description, const TArray<FItemAmount> &Cost, UTexture2D *Icon);
    void SetDescription(const FText &Description) { mDescription = Description; }
};

UCLASS()
class HYPERPIPES_API UHyperpipesGameInstanceModule : public UGameInstanceModule
{
    GENERATED_BODY()
  public:
    UHyperpipesGameInstanceModule();
    virtual void DispatchLifecycleEvent(ELifecyclePhase Phase) override;

  private:
    /** Applies the "Show in the Hyper tab" setting; bound to its change so the build menu follows at once. */
    UFUNCTION()
    void PlaceInMenu();
};

UCLASS()
class HYPERPIPES_API UHyperpipesWorldModule : public UGameWorldModule
{
    GENERATED_BODY()
  public:
    UHyperpipesWorldModule();
    virtual void DispatchLifecycleEvent(ELifecyclePhase Phase) override;
};

/** A Flux pipe and the flow limit typed into its run (m³/s). */
USTRUCT()
struct FHyperpipesRecord
{
    GENERATED_BODY()
    UPROPERTY(SaveGame)
    TObjectPtr<class AFGBuildablePipeline> Pipe;
    UPROPERTY(SaveGame)
    float Limit = 0.f;
    bool operator==(const FHyperpipesRecord &Other) const { return Pipe == Other.Pipe && Limit == Other.Limit; }
};

/** The last Flux limit a player typed in: their new runs start at it. */
USTRUCT()
struct FHyperpipesPlayerLimit
{
    GENERATED_BODY()
    UPROPERTY(SaveGame)
    FPlayerInfoHandle Player;
    UPROPERTY(SaveGame)
    float Limit = 0.f;
};

/** A Hyper Valve's limit and, for an Overflow Valve, the fill of what feeds it at which it opens. The game's own copy of a
 *  valve's limit is capped at 600 m³/min by the valve itself every tick, so the mod keeps its own. */
USTRUCT()
struct FHyperpipesValveRecord
{
    GENERATED_BODY()
    UPROPERTY(SaveGame)
    TObjectPtr<class AFGBuildablePipelinePump> Valve;
    /** m³/s; below 0, none set (the full 60,000 m³/min). */
    UPROPERTY(SaveGame)
    float Limit = -1.f;
    /** 0 to 1; below 0, the default. */
    UPROPERTY(SaveGame)
    float Threshold = -1.f;
    bool operator==(const FHyperpipesValveRecord &Other) const { return Valve == Other.Valve && Limit == Other.Limit && Threshold == Other.Threshold; }
};

/** Each Flux pipe's limit, kept in the save and sent to clients (the game neither saves nor replicates a pipe's limit). */
UCLASS()
class HYPERPIPES_API AHyperpipesSubsystem : public AModSubsystem, public IFGSaveInterface
{
    GENERATED_BODY()
  public:
    AHyperpipesSubsystem();
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty> &OutLifetimeProps) const override;
    virtual void BeginPlay() override;
    virtual bool ShouldSave_Implementation() const override { return true; }
    virtual void PreSaveGame_Implementation(int32 SaveVersion, int32 GameVersion) override;

    static AHyperpipesSubsystem *Get(const UObject *Context);
    /** The limit a Flux pipe has on record, if any (m³/s). */
    const float *Find(const class AFGBuildablePipeline *Pipe) const;
    /** Server: sets a whole run of connected Flux pipes to PerMinute (m³/min). A UFUNCTION so tests and other mods can call it. */
    UFUNCTION(BlueprintCallable, Category = "Hyperpipes")
    void SetRunLimit(class AFGBuildablePipeline *Pipe, float PerMinute);
    /** Server: Player's new runs start at PerMinute from now on. */
    void Remember(const FPlayerInfoHandle &Player, float PerMinute);
    /** Server: gives a Flux pipe just built, or placed by a blueprint, its limit on the next tick: the game connects it and notes who built it first. */
    void Queue(class AFGBuildable *Built);
    /** Server: the pieces a pipe was split or merged into keep its limit. */
    void Inherit(const class AFGBuildablePipeline *From, class AFGBuildablePipeline *To);
    /** A Hyper Valve's record, if it has been set. */
    const FHyperpipesValveRecord *FindValve(const class AFGBuildablePipelinePump *Valve) const;
    /** Server: a Hyper Valve's limit (m³/min, 0 closes it) and, for an Overflow Valve, the percent full at which it opens
     *  (below 0 keeps it). A UFUNCTION so tests and other mods can call it. */
    UFUNCTION(BlueprintCallable, Category = "Hyperpipes")
    void SetValve(class AFGBuildablePipelinePump *Valve, float PerMinute, float ThresholdPercent);

  private:
    UFUNCTION()
    void OnBuilt(class AFGBuildable *Buildable);
    UFUNCTION()
    void OnRep_Shown(const TArray<FHyperpipesRecord> &Before);
    UFUNCTION()
    void OnRep_Settings();
    /** Server: a Hyperpipes session setting changed; applies 0.25 s after a burst of changes (a dragged slider) ends. */
    void OnSetting(FString Id, FVariant Value);
    FTimerHandle SettingsTimer;
    void Place(class AFGBuildablePipeline *Pipe);
    void PlaceQueued();
    TArray<TWeakObjectPtr<class AFGBuildablePipeline>> Queued;
    float NewRunLimit(const FPlayerInfoHandle &Player) const;
#if HYPERPIPES_SELFTEST
    friend struct FHyperpipesSelfTest;
    FTimerHandle TestTimer;
#endif
    void Record(class AFGBuildablePipeline *Pipe, float Limit);
    void Publish();

    UPROPERTY(SaveGame)
    TArray<FHyperpipesRecord> Records;
    // ponytail: clients get the first 2,048 records (the engine refuses to replicate a longer array); past that a client
    // shows the Flux default in look-at text and the window. Fluid moves on the server, so flow is right regardless.
    UPROPERTY(ReplicatedUsing = OnRep_Shown)
    TArray<FHyperpipesRecord> Shown;
    /** This save's settings (tier limits in m³/min, then buffer capacities in m³), for clients; the host reads the save's. */
    UPROPERTY(ReplicatedUsing = OnRep_Settings)
    TArray<float> Settings;
    /** Limit a new Flux run starts at (m³/s): the last its builder typed in. A pipe built onto a run takes the run's. */
    UPROPERTY(SaveGame)
    TArray<FHyperpipesPlayerLimit> PlayerLimits;
    /** The same for a player who has typed none, or whom the game can't identify. Saves up to 0.3.1 hold the last anyone typed. */
    UPROPERTY(SaveGame)
    float FluxLimit = 0.f;
    UPROPERTY(SaveGame)
    TArray<FHyperpipesValveRecord> Valves;
    // ponytail: as Shown, the first 2,048 go to clients; past that the window shows the defaults. Fluid moves on the server.
    UPROPERTY(Replicated)
    TArray<FHyperpipesValveRecord> ValvesShown;
};

/** Carries a client's typed Flux limit to the server. */
UCLASS(NotBlueprintable)
class HYPERPIPES_API UHyperpipesRemoteCallObject : public UFGRemoteCallObject
{
    GENERATED_BODY()
  public:
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty> &OutLifetimeProps) const override;
    UFUNCTION(Server, Reliable)
    void Server_SetLimit(class AFGBuildablePipeline *Pipe, float PerMinute);
    UFUNCTION(Server, Reliable)
    void Server_SetValve(class AFGBuildablePipelinePump *Valve, float PerMinute, float ThresholdPercent);

  private:
    UPROPERTY(Replicated)
    bool mForceNetField_UHyperpipesRemoteCallObject = false;
};

/** The flow window (Hyperbelt's speed window, in Slate). mInteractObject is a Flux pipe or a Hyper Valve. */
UCLASS()
class HYPERPIPES_API UHyperpipesFlowWidget : public UFGInteractWidget
{
    GENERATED_BODY()
  public:
    UHyperpipesFlowWidget(const FObjectInitializer &ObjectInitializer);
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeConstruct() override;
    virtual FReply NativeOnPreviewKeyDown(const FGeometry &Geometry, const FKeyEvent &Key) override;
    virtual FReply NativeOnKeyDown(const FGeometry &Geometry, const FKeyEvent &Key) override;
    virtual void OnEscapePressed_Implementation() override;
    virtual void ReleaseSlateResources(bool ReleaseChildren) override;

  private:
    FReply Apply();
    FReply Close();
    FReply Details();
    TSharedPtr<class SBox> ContentRoot;
    TSharedPtr<class SEditableTextBox> Field, ThresholdField;
    bool bClosing = false;
};
