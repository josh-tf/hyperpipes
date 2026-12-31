#include "Hyperpipes.h"
#include "HyperpipesHologram.h"
#include "HyperCosts.h"
#include "Buildables/FGBuildablePipeline.h"
#include "Buildables/FGBuildablePipelineAttachment.h"
#include "Buildables/FGBuildablePipelineJunction.h"
#include "Buildables/FGBuildablePipelinePump.h"
#include "Buildables/FGBuildablePipeReservoir.h"
#include "Algo/Find.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Rendering/DrawElements.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/Font.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "EngineUtils.h"
#include "FGBlueprintSubsystem.h"
#include "FGBuildEffectActor.h"
#include "FGBuildableSubsystem.h"
#include "FGCharacterPlayer.h"
#include "FGColoredInstanceMeshProxy.h"
#include "FGHUD.h"
#include "FGInputLibrary.h"
#include "FGPipeConnectionComponent.h"
#include "FGPipeSubsystem.h"
#include "FGPlayerController.h"
#include "FGResearchTree.h"
#include "GameFramework/GameModeBase.h"
#include "Kismet/GameplayStatics.h"
#include "SessionSettings/SessionSetting.h"
#include "SessionSettings/SessionSettingsManager.h"
#include "Settings/FGUserSetting.h"
#include "Settings/FGUserSettingApplyType.h"
#include "Framework/Application/SlateApplication.h"
#include "Materials/MaterialInstance.h"
#include "Internationalization/StringTableRegistry.h"
#include "Modules/ModuleManager.h"
#include "Net/UnrealNetwork.h"
#include "Patching/NativeHookManager.h"
#include "Styling/CoreStyle.h"
#include "Subsystem/SubsystemActorManager.h"
#include "TimerManager.h"
#include "UI/FGGameUI.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectArray.h"
#include "UObject/UObjectIterator.h"
#include "Engine/GameInstance.h"
#include "UObject/ConstructorHelpers.h"
#include "Brushes/SlateImageBrush.h"
#include "Configuration/ConfigManager.h"
#include "Configuration/Properties/ConfigPropertyBool.h"
#include "Configuration/Properties/ConfigPropertySection.h"
#include "Configuration/Properties/WidgetExtension/CP_Section.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

DEFINE_LOG_CATEGORY_STATIC(LogHyperpipes, Log, All);
// Text that make-assets.py puts in assets. Python can only give an asset fixed English or a string table entry,
// so it names these, and they are translated with the rest.
class FHyperpipesModule : public FDefaultGameModuleImpl
{
    virtual void StartupModule() override
    {
        LOCTABLE_NEW("Hyperpipes", "Hyperpipes");
        LOCTABLE_SETSTRING("Hyperpipes", "ResearchTree", "Hyperpipes");
        LOCTABLE_SETSTRING("Hyperpipes", "ResearchTreeBefore", "Pipes far faster than Mk.2.");
        LOCTABLE_SETSTRING("Hyperpipes", "ResearchTreeAfter", "Pipes far faster than Mk.2, with junctions, a pump, valves and buffers that keep up.");
    }
    virtual void ShutdownModule() override { FStringTableRegistry::Get().UnregisterStringTable("Hyperpipes"); }
};
IMPLEMENT_MODULE(FHyperpipesModule, Hyperpipes)

// Friend of AFGBuildEffectActor (Config/AccessTransformers.ini): the step that picks a part's build effect materials is private.
// For a material with swap data of its own, which ours need (GiveMaterialsBuildEffects), the game sets the bare vanilla
// effect material, so ours materialised in the vanilla look and then changed. This gives each mesh its own instance of
// that effect material with our colours and textures on it, as the game does itself when the swap data is inherited.
class FHyperpipesBuildEffect
{
public:
    static void Hook()
    {
        SUBSCRIBE_METHOD(AFGBuildEffectActor::ResolveMaterial, [](auto &Scope, AFGBuildEffectActor *Effect, UMeshComponent *Mesh,
                                                                  const TArray<UMaterialInterface *> &Overrides) {
            const TArray<UMaterialInterface *> Before = Mesh ? Mesh->GetMaterials() : TArray<UMaterialInterface *>();
            Scope(Effect, Mesh, Overrides);
            for (int32 Slot = 0; Slot < Before.Num(); ++Slot)
            {
                auto *Ours = Cast<UMaterialInstance>(Before[Slot]);
                const auto *Swap = Ours && Ours->GetPathName().StartsWith(TEXT("/Hyperpipes/")) ? Ours->GetAssetUserData<UFGBuildEffectMaterialSwapAssetData>() : nullptr;
                if (!Swap || !Swap->mBuildEffect)
                    continue;
                UMaterialInstanceDynamic *Material = UMaterialInstanceDynamic::Create(Swap->mBuildEffect, Effect);
                Material->CopyParameterOverrides(Ours);
                Mesh->SetMaterial(Slot, Material);
            }
        });
    }
};

namespace
{
constexpr int32 Tiers = 6;
// The tiers, then the Flux (assets numbered Mk7), whose limit is typed into each run of it.
constexpr int32 Kinds = Tiers + 1;
// The Flux's range, m³/min: from a vanilla Mk.2 up to Mk.6, the most feasibility.md measured exact.
constexpr float FluxMinPerMinute = 600.f, FluxMaxPerMinute = 60000.f;
// m³ a minute per tier (the game's limits are m³ a second, 10 on a vanilla Mk.2). research/feasibility.md: exact to
// 60,000 once each box holds limit/10 times its vanilla volume, with vanilla head lift.
constexpr float TierPerMinute[Tiers] = {1200.f, 2400.f, 6000.f, 15000.f, 30000.f, 60000.f};
// Junction and pump take the fastest tier's limit, so they never cap a run; the pipes set its pace.
constexpr float AttachmentPerMinute = 60000.f;
const TCHAR *const VanillaFactory = TEXT("/Game/FactoryGame/Buildable/Factory/");

// Our icons (scripts/make-icons.py), or the vanilla part's (the Mk.2 pipe's, or the valve's) if one is missing.
UTexture2D *Icon(const FString &Name)
{
    if (UTexture2D *Ours = LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("/Hyperpipes/Icon_%s.Icon_%s"), *Name, *Name), nullptr, LOAD_NoWarn))
        return Ours;
    const TCHAR *Fallback = Name.StartsWith(TEXT("Hypervalve")) ? TEXT("PipeValve/Desc_Valve.Desc_Valve_C") : TEXT("PipelineMk2/Desc_PipelineMK2.Desc_PipelineMK2_C");
    UE_LOG(LogHyperpipes, Warning, TEXT("Missing icon %s; using %s's"), *Name, Fallback);
    UClass *Vanilla = LoadClass<UFGItemDescriptor>(nullptr, *FString::Printf(TEXT("%s%s"), VanillaFactory, Fallback));
    return Vanilla ? UFGItemDescriptor::GetBigIcon(Vanilla) : nullptr;
}

// Every Hyperpipes buildable class, to its flow limit (m³/s).
TMap<const UClass *, float> Limits;
const float *LimitOf(const UObject *Buildable) { return Limits.Find(Buildable->GetClass()); }
UClass *FluxClass = nullptr;
bool IsFlux(const UObject *Buildable) { return Buildable && FluxClass && Buildable->GetClass() == FluxClass; }
// The Hyper Valve and Overflow Valve: children of the game's valve, itself a pump with no head lift.
UClass *ValveClass = nullptr, *OverflowClass = nullptr;
bool IsOverflow(const UObject *Buildable) { return Buildable && OverflowClass && Buildable->GetClass() == OverflowClass; }
bool IsValve(const UObject *Buildable) { return Buildable && ValveClass && (Buildable->GetClass() == ValveClass || IsOverflow(Buildable)); }
// An Overflow Valve holds what feeds it at this fill unless one is typed in: 100%, which a junction reaches only once its
// main line backs up (about 50% while it flows freely; research, valves). It opens and closes gradually, by OverflowRate
// a second for each 100% the fill is off, rather than in one tick: a junction's box drains in a tick or two at 60,000, so
// an on/off valve flapped and passed a few percent of what it should.
constexpr float DefaultThreshold = 1.f, OverflowRate = 0.25f;
// Each valve's entry is added as it begins play, on the game thread: factory ticks run in parallel (ParallelFor), so they
// only look up and change their own value, never add. ponytail: one entry per Overflow Valve ever begun, never pruned.
TMap<TWeakObjectPtr<const AFGBuildablePipelinePump>, float> Openings;

// Session settings (pause menu > Mod Savegame Settings), kept in each save: each tier's limit (m³/min), then each Hyper
// buffer's capacity (m³). A save that never moved a slider stores nothing and takes the defaults.
constexpr int32 Buffers = 2, SettingCount = Tiers + Buffers;
const TCHAR *const BufferAssets[Buffers] = {TEXT("Hyperbuffer"), TEXT("HyperbufferIndustrial")};
constexpr float DefaultSettings[SettingCount] = {1200.f, 2400.f, 6000.f, 15000.f, 30000.f, 60000.f, 400.f, 2400.f};
constexpr float SettingMin[SettingCount] = {600.f, 600.f, 600.f, 600.f, 600.f, 600.f, 100.f, 100.f};
// Pipes stop at 60,000, the most measured exact (and the junctions' and pump's own limit).
constexpr float SettingMax[SettingCount] = {60000.f, 60000.f, 60000.f, 60000.f, 60000.f, 60000.f, 20000.f, 100000.f};
FString SettingKey(int32 Index)
{
    return Index < Tiers ? FString::Printf(TEXT("Hyperpipes.LimitMk%d"), Index + 1) : FString::Printf(TEXT("Hyperpipes.Capacity.%s"), BufferAssets[Index - Tiers]);
}
// This save's settings, as last applied.
float CurrentSettings[SettingCount] = {1200.f, 2400.f, 6000.f, 15000.f, 30000.f, 60000.f, 400.f, 2400.f};
// Each part's buildable and build menu descriptor class, by asset name, and each tier's research (SetUp).
TMap<FString, TPair<UClass *, UClass *>> PartClasses;
UClass *Schematics[Kinds] = {};
// Each Hyper buffer class, to its capacity (m³).
TMap<const UClass *, float> Capacities;
const FFloatProperty *CapacityProperty()
{
    static const FFloatProperty *Property = FindFProperty<FFloatProperty>(AFGBuildablePipeReservoir::StaticClass(), TEXT("mStorageCapacity"));
    return Property;
}

// More flow needs bigger boxes: a box can't pass more in a tick than it holds (feasibility.md, level runs).
void Scale(FFluidBox &Box, float Limit, float Volume)
{
    Box.FlowLimit = Limit;
    Box.MaxContent *= Volume;
}

// A pipe holds what its rate and a climb need, not 100x vanilla. Level, a box passes about 1,000 m³/min per m³ at 30 Hz
// (feasibility.md, Set 10), so L m³/s needs L * 0.06 m³; but a Hyperpump climb needs the boxes after it to hold more pressure:
// at 0.12 a Mk.6 pump gave 2/3 of 60,000 up 40 m, at 0.25 the full rate up 48 m with pipes 129% full of 140%, at 0.4 at 116%
// (Set 13). Never less than the piece holds in vanilla. Less to fill means a fed run delivers and lifts sooner.
constexpr float VolumePerLimit = 0.4f;
TMap<TWeakObjectPtr<const AFGBuildablePipeline>, float> VanillaVolume; // ponytail: one entry per pipe ever begun, never pruned
void Size(AFGBuildablePipeline *Pipe, float Limit)
{
    FFluidBox &Box = *Pipe->GetFluidBox();
    const float Vanilla = VanillaVolume.FindOrAdd(Pipe, Box.MaxContent);
    Box.MaxContent = FMath::Max(Vanilla, Limit * VolumePerLimit);
    Box.FlowLimit = Pipe->mFlowLimit = Limit;
}

// A begun pipe's new limit (a Flux set from its window, or loaded): resized from the vanilla volume recorded at BeginPlay.
void ApplyLimit(AFGBuildablePipeline *Pipe, float Limit)
{
    if (!Pipe->HasActorBegunPlay())
        return; // its BeginPlay (hook below) reads the record
    FFluidBox &Box = *Pipe->GetFluidBox();
    Size(Pipe, Limit);
    Box.Content = FMath::Min(Box.Content, Box.MaxContent * (1.f + Box.MaxOverfillPct));
}

// A limit typed for a Flux run, in m³/s: a whole number of m³ a minute, held to the Flux's range.
float ToFluxLimit(float PerMinute) { return FMath::RoundToFloat(FMath::Clamp(PerMinute, FluxMinPerMinute, FluxMaxPerMinute)) / 60.f; }

// The limit an unrecorded Flux pipe already has of its own, 0 for none: a blueprint keeps it (SetUp marks mFlowLimit as saved).
// Blueprint files are shared between players, so it is held to what the window allows.
float OwnLimit(const AFGBuildablePipeline *Pipe)
{
    return IsFlux(Pipe) && FMath::IsFinite(Pipe->mFlowLimit) && Pipe->mFlowLimit != *LimitOf(Pipe) ? ToFluxLimit(Pipe->mFlowLimit * 60.f) : 0.f;
}

// The Flux pipe joined to a pipe end, if any.
AFGBuildablePipeline *JoinedFlux(const UFGPipeConnectionComponent *End)
{
    const UFGPipeConnectionComponentBase *Other = End ? End->GetConnection() : nullptr;
    auto *Next = Other ? Cast<AFGBuildablePipeline>(Other->GetOwner()) : nullptr;
    return IsFlux(Next) ? Next : nullptr;
}

float CurrentPerMinute(const AFGBuildablePipeline *Pipe)
{
    const AHyperpipesSubsystem *Store = AHyperpipesSubsystem::Get(Pipe);
    const float *Known = Store ? Store->Find(Pipe) : nullptr;
    return 60.f * (Known ? *Known : *LimitOf(Pipe));
}

// The pipe a use or look-at hook was called for. These come from IFGUseableInterface, and the hook lands on the stub the
// interface's function table points at, before `this` is moved back from the interface part to the pipe (as found in
// Hyperbelt). A pointer that is not a live object is stepped back by the interface's offset.
template <typename T> T *Real(T *Received)
{
    const int32 Index = GUObjectArray.ObjectToIndex(Received);
    const FUObjectItem *Item = Index >= 0 ? GUObjectArray.IndexToObject(Index) : nullptr;
    if (Item && Item->GetObject() == Received)
        return Received;
    static const PTRINT Offset = [] {
        const AFGBuildable *Sample = GetDefault<AFGBuildablePipeline>();
        return PTRINT(static_cast<const IFGUseableInterface *>(Sample)) - PTRINT(Sample);
    }();
    return reinterpret_cast<T *>(PTRINT(Received) - Offset);
}

// Using a Flux opens its flow window, straight through the HUD as the game does for any building with a window.
void FluxUse(TCallScope<void (*)(AFGBuildable *, AFGCharacterPlayer *, const FUseState &)> &Scope, AFGBuildable *Received, AFGCharacterPlayer *By,
             const FUseState &)
{
    AFGBuildable *Self = Real(Received);
    if (!IsFlux(Self))
        return;
    Scope.Cancel();
    AFGPlayerController *Player = By && By->IsLocallyControlled() ? Cast<AFGPlayerController>(By->GetController()) : nullptr;
    if (AFGHUD *HUD = Player ? Cast<AFGHUD>(Player->GetHUD()) : nullptr)
        HUD->OpenInteractUI(UHyperpipesFlowWidget::StaticClass(), Self);
}

// Using a Hyper Valve opens the same window (its Blueprint's own window goes to 600 at most).
void ValveUse(TCallScope<void (*)(AFGBuildable *, AFGCharacterPlayer *, const FUseState &)> &Scope, AFGBuildable *Received, AFGCharacterPlayer *By,
              const FUseState &)
{
    AFGBuildable *Self = Real(Received);
    if (!IsValve(Self))
        return;
    Scope.Cancel();
    AFGPlayerController *Player = By && By->IsLocallyControlled() ? Cast<AFGPlayerController>(By->GetController()) : nullptr;
    if (AFGHUD *HUD = Player ? Cast<AFGHUD>(Player->GetHUD()) : nullptr)
        HUD->OpenInteractUI(UHyperpipesFlowWidget::StaticClass(), Self);
}

void FluxLookAt(TCallScope<FText (*)(const AFGBuildable *, AFGCharacterPlayer *, const FUseState &)> &Scope, const AFGBuildable *Received,
                AFGCharacterPlayer *By, const FUseState &State)
{
    const AFGBuildable *Self = Real(Received);
    if (!IsFlux(Self))
        return;
    // The game's function runs first: for an FText return SML copies the result over storage only it constructs
    // (Hyperbelt). Its text is the stock "Press [E] to configure ..." prompt with the player's Use key drawn in.
    const FText Prompt = Scope(Received, By, State);
    const FText Rate = FText::AsNumber(FMath::RoundToInt(CurrentPerMinute(Cast<AFGBuildablePipeline>(Self))));
    Scope.Override(Prompt.IsEmpty() ? FText::Format(NSLOCTEXT("Hyperpipes", "LookAtFlux", "Set flow: {0} m³ per minute"), Rate)
                                    : FText::Format(NSLOCTEXT("Hyperpipes", "LookAtFluxPrompt", "{0}\n{1} m³ per minute"), Prompt, Rate));
}

// Junctions and pumps get a fixed 100 m³ box (junction 10 x 10, pump 5 x 20), not the 100x their 60,000 limit would
// suggest: at 100x neither filled between Mk.1 pipes and passed less (feasibility.md, Sets 9, 10). A box passes about
// 1,000 m³/min per m³ at 30 Hz, so 100 m³ covers Mk.6 with room; the pump at 50 m³ capped Mk.6 at ~50,000.
float AttachmentVolume(const UObject *Attachment) { return Attachment->IsA<AFGBuildablePipelinePump>() ? 20.f : 10.f; }

// The box an Overflow Valve watches: the junction, buffer, pump or machine that feeds it, back along the pipes on its input
// side. Not the pipe just before it: on a junction's side branch that pipe is a dead end, about 93% full while the main
// line flows freely, whereas the junction is about half full then and over 100% once the main line backs up (research,
// valves). A run of pipe that leads to nothing gives its far end.
// ponytail: walks up to 64 pipes every tick; cache per valve if long feeder runs show in a profile.
const FFluidBox *InputBox(AFGBuildablePipelinePump *Valve)
{
    UFGPipeConnectionComponent *End = nullptr;
    for (UFGPipeConnectionComponent *Port : Valve->GetPipeConnections())
        if (Port && Port->GetPipeConnectionType() == EPipeConnectionType::PCT_CONSUMER)
            End = Port;
    const FFluidBox *Last = nullptr;
    for (int32 Hop = 0; End && Hop < 64; ++Hop)
    {
        auto *Other = Cast<UFGPipeConnectionComponent>(End->GetConnection());
        IFGFluidIntegrantInterface *Feed = Other ? Other->GetFluidIntegrant() : nullptr;
        if (!Feed)
            break;
        auto *Pipe = Cast<AFGBuildablePipeline>(Other->GetOwner());
        if (!Pipe)
            return Feed->GetFluidBox();
        Last = Feed->GetFluidBox();
        End = Pipe->GetPipeConnection0() == Other ? Pipe->GetPipeConnection1() : Pipe->GetPipeConnection0();
    }
    return Last;
}

// A Hyper Valve's limit (m³/s) and threshold (0 to 1), from its record or the defaults.
float ValveLimit(const FHyperpipesValveRecord *Record) { return Record && Record->Limit >= 0.f ? Record->Limit : AttachmentPerMinute / 60.f; }
float ValveThreshold(const FHyperpipesValveRecord *Record) { return Record && Record->Threshold >= 0.f ? Record->Threshold : DefaultThreshold; }
// What a valve itself saves of its settings, for blueprints: they copy a building's own properties, not our records. The limit
// is the game's own setting. The threshold has none, so it rides on the flow below which a pump's status light shows standby: a
// 0 to 1 the game reads for nothing else, and a valve has no light. SetUp marks it as saved, with -1 (none) on the class.
const FFloatProperty *UserLimitProperty()
{
    static const FFloatProperty *Property = FindFProperty<FFloatProperty>(AFGBuildablePipelinePump::StaticClass(), TEXT("mUserFlowLimit"));
    return Property;
}
FFloatProperty *CarriedThresholdProperty()
{
    static FFloatProperty *Property = FindFProperty<FFloatProperty>(AFGBuildablePipelinePump::StaticClass(), TEXT("mMinimumFlowPercentForStandby"));
    return Property;
}
const FHyperpipesValveRecord *ValveRecord(const AFGBuildablePipelinePump *Valve)
{
    const AHyperpipesSubsystem *Store = AHyperpipesSubsystem::Get(Valve);
    return Store ? Store->FindValve(Valve) : nullptr;
}

// How far open (0 to 1) an Overflow Valve is this tick: opening while what feeds it is fuller than the threshold, closing
// while it is less full. Starts shut (also after a load).
float Opening(AFGBuildablePipelinePump *Valve, float Threshold, float Dt)
{
    float *Open = Openings.Find(Valve);
    if (!Open)
        return 0.f;
    const FFluidBox *In = InputBox(Valve);
    const float Error = In && In->MaxContent > 0.f ? In->Content / In->MaxContent - Threshold : -1.f;
    *Open = FMath::Clamp(*Open + OverflowRate * Error * Dt, 0.f, 1.f);
    return *Open;
}

// The pump puts its own limit (10) back on itself and its box every tick, so ours goes back on after (feasibility.md).
// A Hyper Valve takes the limit on its record (the game's own copy, which it caps at 600, is put back to match, as a valve
// set to 0 is shut by the game's code); an Overflow Valve opens that far only as what feeds it fills. The Hyperpump
// ignores the game's slider, as before: it would be capped at 600 the same way.
void KeepPumpLimit(AFGBuildablePipelinePump *Pump, float Dt)
{
    const float *Limit = LimitOf(Pump);
    if (!Limit)
        return;
    static const FFloatProperty *Default = FindFProperty<FFloatProperty>(AFGBuildablePipelinePump::StaticClass(), TEXT("mDefaultFlowLimit"));
    if (Default)
        Default->SetPropertyValue_InContainer(Pump, *Limit);
    float Flow = *Limit;
    if (IsValve(Pump))
    {
        const FHyperpipesValveRecord *Record = ValveRecord(Pump);
        const float Set = FMath::Min(ValveLimit(Record), *Limit);
        if (UserLimitProperty())
            UserLimitProperty()->SetPropertyValue_InContainer(Pump, Record && Record->Limit >= 0.f ? Set : -1.f);
        if (IsOverflow(Pump) && CarriedThresholdProperty())
            CarriedThresholdProperty()->SetPropertyValue_InContainer(Pump, Record ? Record->Threshold : -1.f);
        Flow = Set;
        // A box's limit of 0 means unlimited to the simulation (FFluidBox); a shut Overflow Valve takes a trickle instead.
        if (IsOverflow(Pump) && Set > 0.f)
            Flow = FMath::Max(Set * Opening(Pump, ValveThreshold(Record), Dt), 0.001f);
    }
    Pump->GetFluidBox()->FlowLimit = Flow;
}

// A valve beginning play with no record but a limit of its own was placed by a blueprint: it keeps what it had there. Before its
// first tick, which caps the game's copy at 600 and then puts it back to the record's (KeepPumpLimit).
void AdoptValve(AFGBuildablePipelinePump *Valve)
{
    AHyperpipesSubsystem *Store = AHyperpipesSubsystem::Get(Valve);
    const float Limit = UserLimitProperty() ? UserLimitProperty()->GetPropertyValue_InContainer(Valve) : -1.f;
    if (!Store || !(Limit >= 0.f) || Store->FindValve(Valve))
        return;
    const float Threshold = IsOverflow(Valve) && CarriedThresholdProperty() ? CarriedThresholdProperty()->GetPropertyValue_InContainer(Valve) : -1.f;
    Store->SetValve(Valve, Limit * 60.f, Threshold >= 0.f ? Threshold * 100.f : -1.f);
}

// Also its capacity from the settings, so a changed one reaches every buffer by its next tick.
void KeepBufferLimit(AFGBuildablePipeReservoir *Buffer)
{
    const float *Limit = LimitOf(Buffer);
    if (!Limit)
        return;
    FFluidBox &Box = *Buffer->GetFluidBox();
    Box.FlowLimit = *Limit;
    if (const float *Capacity = Capacities.Find(Buffer->GetClass()))
    {
        Box.MaxContent = *Capacity;
        if (CapacityProperty())
            CapacityProperty()->SetPropertyValue_InContainer(Buffer, *Capacity);
    }
}

// The build effect copies only the parameters an instance sets itself (CopyParameterOverrides), not those it inherits, so
// without its parent's ours lost its normal map and settings while it materialised. Read from the game's own parent at
// runtime: the copies in the modding project are older, and their spline offsets stop pipes and belts bending.
// Each value is the one the instance already inherits, so its normal look does not change.
template <typename ValueType>
void AddMissing(TArray<ValueType> &Ours, const TArray<ValueType> &Parents)
{
    for (const ValueType &Value : Parents)
        if (!Ours.ContainsByPredicate([&Value](const ValueType &Own) { return Own.ParameterInfo == Value.ParameterInfo; }))
            Ours.Add(Value);
}

void CopyParentOverrides(UMaterialInterface *Material)
{
    auto *Ours = Cast<UMaterialInstance>(Material);
    const auto *Parent = Ours ? Cast<UMaterialInstance>(Ours->Parent.Get()) : nullptr;
    // The pipes' parent is our own (MI_HyperpipeBase): they set what the effect needs, and it knows its own spline offsets.
    if (!Parent || Parent->GetPathName().StartsWith(TEXT("/Hyperpipes/")))
        return;
    AddMissing(Ours->ScalarParameterValues, Parent->ScalarParameterValues);
    AddMissing(Ours->VectorParameterValues, Parent->VectorParameterValues);
    AddMissing(Ours->DoubleVectorParameterValues, Parent->DoubleVectorParameterValues);
    AddMissing(Ours->TextureParameterValues, Parent->TextureParameterValues);
}

// A buildable's sparse data names its build effect (the pipes' own starts at once). It is private to the vanilla package,
// so our cooked Blueprints lose it and the game plays its default effect, which waits about 3 s before a pipe appears.
void GiveBuildEffect(UClass *Buildable)
{
    UObject *Defaults = Buildable->GetDefaultObject();
    const UObject *Vanilla = Buildable->GetSuperClass()->GetDefaultObject();
    const FProperty *Sparse = AFGBuildable::StaticClass()->FindPropertyByName(TEXT("mBuildableSparseDataCDO"));
    // Not every vanilla part has one.
    if (!Sparse || CastChecked<AFGBuildable>(Defaults)->GetBuildableSparseData() || !CastChecked<AFGBuildable>(Vanilla)->GetBuildableSparseData())
        return;
    Sparse->CopyCompleteValue_InContainer(Defaults, Vanilla);
}

UFGBuildEffectMaterialSwapAssetData *SwapOf(UMaterialInterface *Material)
{
    UFGBuildEffectMaterialSwapAssetData *Swap = nullptr;
    for (UMaterialInterface *Up = Material; Up && !Swap; Up = Cast<UMaterialInstance>(Up) ? Cast<UMaterialInstance>(Up)->Parent.Get() : nullptr)
        Swap = Up->GetAssetUserData<UFGBuildEffectMaterialSwapAssetData>();
    return Swap;
}

// The pump's material calls its reflection texture "Relf", the valve's build effect "ReflectionMap". A name a material
// doesn't have is ignored, so adding the second leaves the finished pump as it is.
void RenameReflection(UMaterialInstance *Pump)
{
    if (const FTextureParameterValue *Found = Pump->TextureParameterValues.FindByPredicate([](const FTextureParameterValue &Value) { return Value.ParameterInfo.Name == TEXT("Relf"); }))
    {
        FTextureParameterValue Reflection = *Found;
        Reflection.ParameterInfo.Name = TEXT("ReflectionMap");
        Pump->TextureParameterValues.Add(Reflection);
    }
}

// The build gun's materialise effect looks for swap data on the material itself; ours are new instances of the game's
// pipe material, so each gets a copy of the nearest one up its parent chain (as Hyperbelt's materials do).
void GiveMaterialsBuildEffects()
{
    TArray<FString> Paths;
    for (int32 Tier = 1; Tier <= Kinds; ++Tier)
        Paths.Add(FString::Printf(TEXT("/Hyperpipes/MI_HyperpipeMk%d.MI_HyperpipeMk%d"), Tier, Tier));
    Paths.Append({TEXT("/Hyperpipes/MI_Hyperjunction.MI_Hyperjunction"), TEXT("/Hyperpipes/MI_HyperjunctionT.MI_HyperjunctionT"), TEXT("/Hyperpipes/MI_Hyperpump.MI_Hyperpump"),
                  TEXT("/Hyperpipes/MI_Hypervalve.MI_Hypervalve"), TEXT("/Hyperpipes/MI_Hyperlights.MI_Hyperlights")});
    for (const FString &Path : Paths)
    {
        UMaterialInterface *Material = LoadObject<UMaterialInterface>(nullptr, *Path);
        if (!Material || Material->GetAssetUserData<UFGBuildEffectMaterialSwapAssetData>())
            continue;
        // The fittings all take the game's valve's: their own parents are other buildings' materials (scripts/make-assets.py,
        // GLOWING), and the Mk.2 pump has none, so it materialised in the dark fallback material.
        const bool bPipe = Path.Contains(TEXT("MI_HyperpipeMk"));
        UFGBuildEffectMaterialSwapAssetData *Swap = SwapOf(bPipe ? Material : LoadObject<UMaterialInterface>(nullptr,
            TEXT("/Game/FactoryGame/Buildable/Factory/PipeValve/Material/MI_PipeValve_01.MI_PipeValve_01")));
        if (!Swap)
        {
            UE_LOG(LogHyperpipes, Warning, TEXT("%s has no build effect to copy"), *Path);
            continue;
        }
        CopyParentOverrides(Material);
        if (Path.Contains(TEXT("MI_Hyperpump")))
            RenameReflection(CastChecked<UMaterialInstance>(Material));
        Material->AddToRoot();
        Material->AddAssetUserData(DuplicateObject(Swap, Material));
    }
}

// Our junctions', pump's and buffers' look: the game's own mesh with our material (scripts/make-assets.py; none for the
// buffers, which keep the game's), and our light bands (scripts/make-lights.py) as a second mesh on it. The game's meshes are not re-imported: they carry eight
// UV sets, and the pump's material animates its pistons through them.
struct FLook
{
    FName Mesh;
    const TCHAR *Material, *Lights;
    FName Painted; // the game's material that ours replaces. Not always slot 0: the valve's window comes before its body.
    UMaterialInterface *LoadedMaterial = nullptr;
    UStaticMesh *LoadedLights = nullptr;
};
FLook JunctionLook{TEXT("SM_Pipe_Junction_Cross_01"), TEXT("/Hyperpipes/MI_Hyperjunction.MI_Hyperjunction"),
                   TEXT("/Hyperpipes/SM_HyperjunctionLights.SM_HyperjunctionLights"), TEXT("MI_PipeJunction")};
FLook TJunctionLook{TEXT("SM_PipeJunction_T_01"), TEXT("/Hyperpipes/MI_HyperjunctionT.MI_HyperjunctionT"),
                    TEXT("/Hyperpipes/SM_HyperjunctionTLights.SM_HyperjunctionTLights"), TEXT("MI_PipeJunction_T")};
FLook PumpLook{TEXT("SM_PipePumpMk2_01"), TEXT("/Hyperpipes/MI_Hyperpump.MI_Hyperpump"), TEXT("/Hyperpipes/SM_HyperpumpLights.SM_HyperpumpLights"),
               TEXT("MI_Pump_MK2")};
FLook ValveLook{TEXT("SM_PipeValve_01"), TEXT("/Hyperpipes/MI_Hypervalve.MI_Hypervalve"), TEXT("/Hyperpipes/SM_HypervalveLights.SM_HypervalveLights"),
                TEXT("MI_PipeValve_01")};
FLook OverflowLook{TEXT("SM_PipeValve_01"), TEXT("/Hyperpipes/MI_Hypervalve.MI_Hypervalve"), // the same valve with a third band
                   TEXT("/Hyperpipes/SM_HypervalveOverflowLights.SM_HypervalveOverflowLights"), TEXT("MI_PipeValve_01")};
FLook BufferLook{TEXT("SM_FluidContainer_01"), nullptr, TEXT("/Hyperpipes/SM_HyperbufferLights.SM_HyperbufferLights")};
FLook BufferIndustrialLook{TEXT("SM_IndustrialFluidContainer"), nullptr,
                           TEXT("/Hyperpipes/SM_HyperbufferIndustrialLights.SM_HyperbufferIndustrialLights")};
FLook *const Looks[] = {&JunctionLook, &TJunctionLook, &PumpLook, &ValveLook, &OverflowLook, &BufferLook, &BufferIndustrialLook};

void LoadLooks()
{
    for (FLook *Look : Looks)
    {
        Look->LoadedMaterial = Look->Material ? LoadObject<UMaterialInterface>(nullptr, Look->Material) : nullptr;
        Look->LoadedLights = LoadObject<UStaticMesh>(nullptr, Look->Lights);
        if ((Look->Material && !Look->LoadedMaterial) || !Look->LoadedLights)
        {
            UE_LOG(LogHyperpipes, Warning, TEXT("%s keeps the vanilla look: %s or %s did not load"), *Look->Mesh.ToString(),
                   Look->Material ? Look->Material : TEXT("-"), Look->Lights);
            Look->LoadedMaterial = nullptr;
            Look->LoadedLights = nullptr;
            continue;
        }
        if (Look->LoadedMaterial)
            Look->LoadedMaterial->AddToRoot();
        Look->LoadedLights->AddToRoot();
    }
}

TArray<int32> PaintedSlots(const FLook &Look, const UStaticMeshComponent *Mesh)
{
    TArray<int32> Slots;
    for (int32 Slot = 0; Slot < Mesh->GetNumMaterials(); ++Slot)
        if (const UMaterialInterface *Material = Mesh->GetMaterial(Slot); Material && Material->GetFName() == Look.Painted)
            Slots.Add(Slot);
    return Slots;
}

// Runs as one of our junctions, pumps or buffers begins play, before its components do, so its instanced mesh joins the
// instances of our material rather than the game's (instances are grouped by mesh and material).
void Dress(AFGBuildable *Attachment)
{
    if (!LimitOf(Attachment) || IsRunningDedicatedServer())
        return;
    TInlineComponentArray<UStaticMeshComponent *> Meshes(Attachment);
    for (UStaticMeshComponent *Mesh : Meshes)
    {
        FLook *const *Found = Mesh->GetStaticMesh() ? Algo::FindByPredicate(Looks, [&](const FLook *L)
            { return L->Mesh == Mesh->GetStaticMesh()->GetFName() && (L == &OverflowLook) == IsOverflow(Attachment); }) : nullptr;
        if (!Found || !(*Found)->LoadedLights)
            continue;
        const FLook &Look = **Found;
        UFGColoredInstanceMeshProxy *Proxy = Cast<UFGColoredInstanceMeshProxy>(Mesh);
        const bool Instanced = Look.LoadedMaterial && Proxy && Proxy->mInstanceHandle.IsInstanced();
        if (Instanced) // already in the game's group: leave it, then rejoin with our material
            Proxy->SetInstanced(false);
        if (Look.LoadedMaterial)
            for (const int32 Slot : PaintedSlots(Look, Mesh))
                Mesh->SetMaterial(Slot, Look.LoadedMaterial);
        if (Instanced)
        {
            Proxy->mInstanceManager = nullptr;
            Proxy->SetInstanced(true);
        }
        // The game's instanced proxy, so every building's bands draw as one batch per look, as its own meshes do. A plain
        // component was one more primitive per junction, pump and buffer, which a big pipe network paid in frame rate.
        auto *LightsProxy = NewObject<UFGColoredInstanceMeshProxy>(Attachment, TEXT("HyperpipesLights"));
        LightsProxy->mBlockColoring = true; // the bands stay white, whatever swatch the building is painted with
        // Instanced, the game's instance manager draws it, culled by this category, not the component's own cull distance.
        LightsProxy->SetOptimizationCategory(Proxy ? Proxy->mOptimizationCategory : EDistanceCullCategory::FGDCC_BuildingSmall);
        UStaticMeshComponent *Lights = LightsProxy;
        Lights->SetStaticMesh(Look.LoadedLights);
        Lights->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Lights->SetCastShadow(false);
        Lights->SetMobility(Mesh->Mobility);
        Lights->SetCullDistance(Mesh->LDMaxDrawDistance > 0.f ? Mesh->LDMaxDrawDistance : 20000.f); // as far as the mesh, else 200 m
        Lights->SetupAttachment(Mesh); // the bands were modelled in the game mesh's own space
        Lights->RegisterComponent();
        static bool Logged = false;
        UE_CLOG(!Logged, LogHyperpipes, Log, TEXT("Dressed %s: its %s was %s instanced"), *Attachment->GetName(), *Mesh->GetClass()->GetName(),
                Instanced ? TEXT("already") : TEXT("not yet"));
        Logged = true;
        return;
    }
    static bool Warned = false;
    UE_CLOG(!Warned, LogHyperpipes, Warning, TEXT("%s keeps the vanilla look: none of our looks' meshes found"), *Attachment->GetName());
    Warned = true;
}

void CopyProperty(UClass *Owner, const TCHAR *Name, const UObject *From, UObject *To)
{
    if (const FProperty *Property = Owner->FindPropertyByName(Name))
        Property->CopyCompleteValue_InContainer(To, From);
}

void SetText(UObject *Object, const TCHAR *Name, const FText &Value)
{
    if (const auto *Property = FindFProperty<FTextProperty>(Object->GetClass(), Name))
        Property->SetPropertyValue_InContainer(Object, Value);
}

TArray<FItemAmount> Items(std::initializer_list<TPair<const TCHAR *, int32>> List)
{
    TArray<FItemAmount> Result;
    for (const auto &[Name, Amount] : List)
    {
        if (UClass *Item = LoadClass<UFGItemDescriptor>(nullptr, *FString::Printf(TEXT("/Game/FactoryGame/Resource/Parts/%s/Desc_%s.Desc_%s_C"), Name, Name, Name)))
            Result.Add(FItemAmount(Item, Amount));
        else
            UE_LOG(LogHyperpipes, Error, TEXT("No such item: %s; left out of a Hyperpipes cost"), Name);
    }
    return Result;
}

// A number as typed, to the nearest whole one; -1 if it isn't one. Thousands separators differ by language: spaces and
// apostrophes are ignored, and so is a point or comma with exactly three digits after it. One other is the decimal point.
float TypedNumber(const FString &Text)
{
    FString Typed, Number;
    for (const TCHAR Char : Text) // the no-break spaces are not "whitespace" to every platform
        if (!FChar::IsWhitespace(Char) && Char != 0xA0 && !(Char >= 0x2000 && Char <= 0x200A) && Char != 0x202F && Char != TEXT('\'') && Char != 0x2019)
            Typed.AppendChar(Char);
    const auto IsDigit = [&Typed](int32 At) { return At < Typed.Len() && Typed[At] >= TEXT('0') && Typed[At] <= TEXT('9'); };
    bool bPoint = false, bDigits = false;
    for (int32 i = 0; i < Typed.Len(); ++i)
    {
        if (IsDigit(i))
        {
            Number.AppendChar(Typed[i]);
            bDigits = true;
        }
        else if (Typed[i] != TEXT('.') && Typed[i] != TEXT(','))
            return -1.f;
        else if (!(IsDigit(i + 1) && IsDigit(i + 2) && IsDigit(i + 3) && !IsDigit(i + 4)))
        {
            if (bPoint)
                return -1.f;
            Number.AppendChar(TEXT('.'));
            bPoint = true;
        }
    }
    return bDigits ? FMath::RoundToFloat(FCString::Atof(*Number)) : -1.f;
}

FText Number(float Value) { return FText::AsNumber(FMath::RoundToInt(Value)); }
FText PipeInfo(float PerMinute)
{
    return FText::Format(NSLOCTEXT("Hyperpipes", "PipeInfo", "Carries up to {0} m³ of fluid per minute.\nUsed to transport fluids."), Number(PerMinute));
}
FText TierName(int32 Tier) { return FText::Format(NSLOCTEXT("Hyperpipes", "PipeName", "Hyperpipe Mk.{0}"), Tier + 1); }
FText ResearchInfo(int32 Tier, float PerMinute)
{
    return Tier == 0 ? FText::Format(NSLOCTEXT("Hyperpipes", "ResearchFirst", "Unlocks the {0} (up to {1} m³ per minute), the Hyperjunction and T-Junction, the Hyperpump, the Hyper Valve and Overflow Valve, and the Hyper Fluid Buffers."),
                                     TierName(Tier), Number(PerMinute))
                     : FText::Format(NSLOCTEXT("Hyperpipes", "ResearchInfo", "Unlocks the {0}: up to {1} m³ of fluid per minute."), TierName(Tier), Number(PerMinute));
}
FText BufferInfo(int32 Buffer, float Capacity)
{
    return Buffer == 0 ? FText::Format(NSLOCTEXT("Hyperpipes", "BufferInfo", "Holds {0} m³ of fluid and fills or drains at up to 60,000 m³ per minute."), Number(Capacity))
                       : FText::Format(NSLOCTEXT("Hyperpipes", "IndustrialBufferInfo", "Holds {0} m³ of fluid and fills or drains at up to 60,000 m³ per minute."), Number(Capacity));
}

UClass *Load(const FString &Asset) { return LoadClass<UObject>(nullptr, *FString::Printf(TEXT("/Hyperpipes/%s.%s_C"), *Asset, *Asset)); }

/** May a part of class New be built over what is aimed at? The game's part it is based on, or another of ours on the same one (a Hyper
 * Valve and an Overflow Valve). */
AFGBuildableFactory *UpgradeTarget(const FHitResult &Hit, const UClass *New)
{
    AActor *Aimed = Hit.GetActor();
    if (!New || !IsValid(Aimed) || Aimed->GetClass() == New)
        return nullptr;
    const UClass *Base = New->GetSuperClass();
    return Aimed->GetClass() == Base || (LimitOf(Aimed) && Aimed->GetClass()->GetSuperClass() == Base) ? Cast<AFGBuildableFactory>(Aimed) : nullptr;
}

/** Server: a part built over Old takes over its pipes, the fluid in it and a valve's settings. The game moves belts and power lines only,
 * and Old goes right after this. */
void CarryOver(AFGBuildableFactory *Old, AFGBuildableFactory *New)
{
    if (!Old || !New || !New->HasAuthority() || !LimitOf(New))
        return;
    auto *From = Cast<IFGFluidIntegrantInterface>(Old), *To = Cast<IFGFluidIntegrantInterface>(New);
    AFGPipeSubsystem *Networks = AFGPipeSubsystem::Get(New->GetWorld());
    if (!From || !To || !Networks)
        return;
    TInlineComponentArray<UFGPipeConnectionComponent *> Pipes(Old);
    for (UFGPipeConnectionComponent *Pipe : Pipes)
    {
        UFGPipeConnectionComponentBase *Other = Pipe->GetConnection();
        auto *Ours = FindObjectFast<UFGPipeConnectionComponent>(New, Pipe->GetFName()); // both are the same part of the game's
        if (!Other || !Ours || Ours->IsConnected())
            continue;
        Pipe->ClearConnection();
        Ours->SetConnection(Other);
    }
    // It joined a network of its own as it began, with no pipes yet: again, now they are there.
    if (New->HasActorBegunPlay())
        Networks->UnregisterFluidIntegrant(To), Networks->RegisterFluidIntegrant(To);
    FFluidBox &Was = *From->GetFluidBox(), &Is = *To->GetFluidBox();
    const float Moved = FMath::Min(Was.Content, FMath::Max(0.f, Is.MaxContent - Is.Content));
    Is.Content += Moved, Was.Content -= Moved;
    auto *OldValve = Cast<AFGBuildablePipelinePump>(Old), *NewValve = Cast<AFGBuildablePipelinePump>(New);
    AHyperpipesSubsystem *Store = OldValve && IsValve(New) ? AHyperpipesSubsystem::Get(New) : nullptr;
    const FHyperpipesValveRecord *Record = Store ? Store->FindValve(OldValve) : nullptr;
    const float Limit = Record ? Record->Limit : OldValve ? OldValve->GetUserFlowLimit() : -1.f, Threshold = Record ? Record->Threshold : -1.f;
    if (Store && Limit >= 0.f)
        Store->SetValve(NewValve, Limit * 60.f, Threshold >= 0.f ? Threshold * 100.f : -1.f);
}

/** The hologram that can be built over other parts, for each of the game's that can't. ponytail: not the pump's, a Blueprint that draws the
 * head lift; ours would lose that drawing. */
void SetHologram(UObject *Defaults)
{
    const FClassProperty *Field = FindFProperty<FClassProperty>(AFGBuildable::StaticClass(), TEXT("mHologramClass"));
    const UObject *Was = Field ? Field->GetObjectPropertyValue_InContainer(Defaults) : nullptr;
    UClass *Ours = Was == AFGPipelineJunctionHologram::StaticClass()     ? AHyperpipesJunctionHologram::StaticClass()
                   : Was == AFGPipelineAttachmentHologram::StaticClass() ? AHyperpipesValveHologram::StaticClass()
                   : Was == AFGPipeReservoirHologram::StaticClass()      ? AHyperpipesBufferHologram::StaticClass()
                                                                         : nullptr;
    if (Ours)
        Field->SetObjectPropertyValue_InContainer(Defaults, Ours);
    else if (!Defaults->IsA<AFGBuildablePipeline>())
        UE_LOG(LogHyperpipes, Display, TEXT("%s keeps the hologram %s: it isn't built over other parts"), *Defaults->GetClass()->GetName(), *GetNameSafe(Was));
}

template <class T> bool Aim(T *Hologram, TObjectPtr<AFGBuildableFactory> &Target, AFGBuildableFactory *Aimed)
{
    Target = Aimed;
    if (Aimed)
        Hologram->SetActorTransform(Aimed->GetActorTransform());
    return Aimed != nullptr;
}
// A buffer's top is for stacking on.
bool OnTop(const FHitResult &Hit) { return Hit.ImpactNormal.Z > .5; }

const TCHAR *const CostsKey = TEXT("Hyperpipes.Costs"); // session setting: HyperCosts.h
// Names, descriptions, limits, costs and unlocks onto the generated classes.
void SetUp()
{
    // ponytail: costs are a first pass, placed like Hyperbelt's; balance once the tiers are playable.
    const TArray<FItemAmount> Research[Kinds] = {
        Items({{TEXT("AluminumPlate"), 100}, {TEXT("Plastic"), 200}, {TEXT("Computer"), 25}}),
        Items({{TEXT("AluminumPlate"), 200}, {TEXT("AluminumCasing"), 100}, {TEXT("Computer"), 50}}),
        Items({{TEXT("ComputerSuper"), 50}, {TEXT("MotorLightweight"), 50}, {TEXT("ModularFrameFused"), 50}}),
        Items({{TEXT("FicsiteMesh"), 100}, {TEXT("TimeCrystal"), 50}, {TEXT("QuantumOscillator"), 25}}),
        Items({{TEXT("DarkMatter"), 100}, {TEXT("PressureConversionCube"), 25}, {TEXT("TemporalProcessor"), 25}}),
        Items({{TEXT("SingularityCell"), 50}, {TEXT("TemporalProcessor"), 50}, {TEXT("ModularFrameFused"), 100}}),
        Items({{TEXT("SingularityCell"), 100}, {TEXT("TemporalProcessor"), 100}, {TEXT("ModularFrameFused"), 200}}),
    };
    // Per pipe, which the build gun scales by length as for vanilla pipes.
    const TArray<FItemAmount> Build[Kinds] = {
        Items({{TEXT("AluminumPlate"), 1}, {TEXT("Plastic"), 1}}),
        Items({{TEXT("AluminumPlate"), 1}, {TEXT("Rubber"), 1}}),
        Items({{TEXT("AluminumPlate"), 1}, {TEXT("AluminumPlateReinforced"), 1}}),
        Items({{TEXT("FicsiteMesh"), 1}, {TEXT("TimeCrystal"), 1}}),
        Items({{TEXT("FicsiteMesh"), 1}, {TEXT("DarkMatter"), 1}}),
        Items({{TEXT("FicsiteMesh"), 1}, {TEXT("SingularityCell"), 1}}),
        Items({{TEXT("FicsiteMesh"), 1}, {TEXT("SingularityCell"), 1}}),
    };
    struct FPart
    {
        FString Asset;
        FText Name, Description;
        float PerMinute;
        TArray<FItemAmount> Cost;
        int32 Research; // tier index whose research unlocks it
    };
    TArray<FPart> Parts;
    for (int32 Tier = 0; Tier < Tiers; ++Tier)
        Parts.Add({FString::Printf(TEXT("HyperpipeMk%d"), Tier + 1),
                   TierName(Tier), PipeInfo(TierPerMinute[Tier]),
                   TierPerMinute[Tier], Build[Tier], Tier});
    // A new Flux pipe runs at Mk.1's limit until a limit is typed in (AHyperpipesSubsystem::Place). Its class sits a hair above
    // that: only a limit other than the class's is written to a blueprint, and a run typed at exactly 1,200 has to be.
    Parts.Add({TEXT("HyperpipeMk7"), NSLOCTEXT("Hyperpipes", "FluxName", "Hyperpipe Flux"),
               FText::Format(NSLOCTEXT("Hyperpipes", "FluxInfo", "Carries up to {0} m³ of fluid per minute, at the limit you set: use it to set the limit of its whole run."),
                             FText::AsNumber(int32(FluxMaxPerMinute))),
               TierPerMinute[0] + .006f, Build[Tiers], Tiers});
    Parts.Add({TEXT("Hyperjunction"), NSLOCTEXT("Hyperpipes", "JunctionName", "Hyperjunction"),
               NSLOCTEXT("Hyperpipes", "JunctionInfo", "Joins or splits Hyperpipes without slowing them down, up to 60,000 m³ per minute."),
               AttachmentPerMinute, Items({{TEXT("AluminumPlate"), 4}, {TEXT("Plastic"), 4}}), 0});
    Parts.Add({TEXT("HyperjunctionT"), NSLOCTEXT("Hyperpipes", "TJunctionName", "Hyper T-Junction"),
               NSLOCTEXT("Hyperpipes", "TJunctionInfo", "Joins or splits Hyperpipes three ways without slowing them down, up to 60,000 m³ per minute."),
               AttachmentPerMinute, Items({{TEXT("AluminumPlate"), 3}, {TEXT("Plastic"), 3}}), 0});
    Parts.Add({TEXT("Hyperpump"), NSLOCTEXT("Hyperpipes", "PumpName", "Hyperpump"),
               NSLOCTEXT("Hyperpipes", "PumpInfo", "Lifts fluid up to 50 m, like a Pipeline Pump Mk.2, at up to 60,000 m³ per minute."),
               AttachmentPerMinute, Items({{TEXT("AluminumPlate"), 4}, {TEXT("MotorLightweight"), 1}, {TEXT("Computer"), 1}}), 0});
    Parts.Add({TEXT("Hypervalve"), NSLOCTEXT("Hyperpipes", "ValveName", "Hyper Valve"),
               NSLOCTEXT("Hyperpipes", "ValveInfo", "Limits the flow through it to anything up to 60,000 m³ per minute; 0 closes it. Fluid passes one way only."),
               AttachmentPerMinute, Items({{TEXT("AluminumPlate"), 4}, {TEXT("Rubber"), 4}}), 0});
    Parts.Add({TEXT("HypervalveOverflow"), NSLOCTEXT("Hyperpipes", "OverflowName", "Hyper Overflow Valve"),
               NSLOCTEXT("Hyperpipes", "OverflowInfo",
                         "Lets fluid through, up to the limit you set, only once the pipe or buffer feeding it is as full as you choose. On a junction's "
                         "side branch it takes only what the main line can't."),
               AttachmentPerMinute, Items({{TEXT("AluminumPlate"), 4}, {TEXT("Rubber"), 4}, {TEXT("Computer"), 1}}), 0});
    // The game's buffers fill and drain at their own limit, whatever pipes feed them; these take the fastest tier's.
    Parts.Add({TEXT("Hyperbuffer"), NSLOCTEXT("Hyperpipes", "BufferName", "Hyper Fluid Buffer"),
               BufferInfo(0, DefaultSettings[Tiers]),
               AttachmentPerMinute, Items({{TEXT("AluminumPlate"), 10}, {TEXT("Plastic"), 10}}), 0});
    Parts.Add({TEXT("HyperbufferIndustrial"), NSLOCTEXT("Hyperpipes", "IndustrialBufferName", "Hyper Industrial Fluid Buffer"),
               BufferInfo(1, DefaultSettings[Tiers + 1]),
               AttachmentPerMinute, Items({{TEXT("AluminumPlate"), 20}, {TEXT("Plastic"), 20}, {TEXT("Computer"), 2}}), 0});

    // The Early game choice of the costs setting (HyperCosts.h): the pipes by tier, then the other parts in
    // the order they were added.
    const TArray<FItemAmount> EarlyResearch[Kinds] = {
        Items({{TEXT("CopperSheet"), 100}}),
        Items({{TEXT("CopperSheet"), 200}, {TEXT("Plastic"), 50}}),
        Items({{TEXT("SteelPlate"), 100}, {TEXT("Plastic"), 100}}),
        Items({{TEXT("SteelPlateReinforced"), 50}, {TEXT("Plastic"), 100}}),
        Items({{TEXT("AluminumPlate"), 100}}),
        Items({{TEXT("AluminumPlate"), 200}, {TEXT("AluminumCasing"), 100}}),
        Items({{TEXT("AluminumPlate"), 200}, {TEXT("AluminumCasing"), 100}}),
    };
    const TArray<FItemAmount> EarlyBuild[] = {
        Items({{TEXT("CopperSheet"), 2}}),
        Items({{TEXT("CopperSheet"), 2}, {TEXT("Plastic"), 1}}),
        Items({{TEXT("SteelPlate"), 1}, {TEXT("Plastic"), 1}}),
        Items({{TEXT("SteelPlateReinforced"), 1}}),
        Items({{TEXT("AluminumPlate"), 1}}),
        Items({{TEXT("AluminumPlate"), 1}, {TEXT("AluminumCasing"), 1}}),
        Items({{TEXT("AluminumPlate"), 1}, {TEXT("AluminumCasing"), 1}}),
        Items({{TEXT("CopperSheet"), 5}}),
        Items({{TEXT("CopperSheet"), 4}}),
        Items({{TEXT("CopperSheet"), 5}, {TEXT("Motor"), 2}}),
        Items({{TEXT("CopperSheet"), 5}, {TEXT("Rotor"), 1}}),
        Items({{TEXT("CopperSheet"), 5}, {TEXT("Rotor"), 2}}),
        Items({{TEXT("CopperSheet"), 20}, {TEXT("SteelPlate"), 5}}),
        Items({{TEXT("CopperSheet"), 40}, {TEXT("SteelPlate"), 20}}),
    };
    check(Parts.Num() == UE_ARRAY_COUNT(EarlyBuild));

    UHyperpipesUnlock *Unlocks[Kinds] = {};
    for (int32 Tier = 0; Tier < Kinds; ++Tier)
    {
        UClass *Schematic = Load(FString::Printf(TEXT("Research_HyperpipeMk%d"), Tier + 1));
        if (!Schematic)
        {
            UE_LOG(LogHyperpipes, Error, TEXT("Could not load Research_HyperpipeMk%d"), Tier + 1);
            continue;
        }
        Schematic->AddToRoot();
        Schematics[Tier] = Schematic;
        Unlocks[Tier] = Cast<UHyperpipesUnlock>(UFGSchematic::GetUnlocks(Schematic)[0]);
        Schematic->GetDefaultObject<UHyperpipesSchematic>()->Setup(
            Parts[Tier].Name,
            Tier == Tiers ? FText::Format(NSLOCTEXT("Hyperpipes", "ResearchFlux", "Unlocks the {0}: you set each run's limit, up to {1} m³ per minute."),
                                          Parts[Tier].Name, FText::AsNumber(int32(FluxMaxPerMinute)))
                          : ResearchInfo(Tier, TierPerMinute[Tier]),
            Research[Tier], Icon(Parts[Tier].Asset));
        HyperCosts::Add(Schematic, EarlyResearch[Tier]);
    }
    for (int32 Order = 0; Order < Parts.Num(); ++Order)
    {
        const FPart &Part = Parts[Order];
        UClass *Buildable = Load(TEXT("Build_") + Part.Asset), *Descriptor = Load(TEXT("Desc_") + Part.Asset), *Recipe = Load(TEXT("Recipe_") + Part.Asset);
        // Every part goes in the build menu where the Mk.2 pipe is, in our own section after it.
        UClass *VanillaDescriptor = LoadClass<UFGItemDescriptor>(nullptr, *FString::Printf(TEXT("%sPipelineMk2/Desc_PipelineMK2.Desc_PipelineMK2_C"), VanillaFactory));
        if (!Buildable || !Descriptor || !Recipe || !Unlocks[Part.Research])
        {
            UE_LOG(LogHyperpipes, Error, TEXT("Could not load %s; it will not be buildable"), *Part.Asset);
            continue;
        }
        // Keep them loaded: an unreferenced Blueprint class is collected between worlds and comes back vanilla.
        for (UClass *Class : {Buildable, Descriptor, Recipe})
            Class->AddToRoot();
        PartClasses.Add(Part.Asset, {Buildable, Descriptor});
        const float Limit = Part.PerMinute / 60.f;
        Limits.Add(Buildable, Limit);
        UObject *Defaults = Buildable->GetDefaultObject();
        GiveBuildEffect(Buildable);
        SetHologram(Defaults);
        if (auto *Pipe = Cast<AFGBuildablePipeline>(Defaults))
            Pipe->mFlowLimit = Limit;
        if (Part.Research == Tiers)
        {
            // Usable, so the crosshair shows the configure prompt and E reaches FluxUse.
            FluxClass = Buildable;
            // The game saves no limit for a pipe. Saves have our records, but a blueprint holds only what the pipes themselves save.
            if (FProperty *Own = AFGBuildablePipeline::StaticClass()->FindPropertyByName(TEXT("mFlowLimit")))
                Own->SetPropertyFlags(CPF_SaveGame);
            if (const auto *Useable = FindFProperty<FBoolProperty>(AFGBuildable::StaticClass(), TEXT("mIsUseable")))
                Useable->SetPropertyValue_InContainer(Defaults, true);
        }
        if (Part.Asset.StartsWith(TEXT("Hypervalve")))
        {
            if (!Buildable->IsChildOf<AFGBuildablePipelinePump>())
                UE_LOG(LogHyperpipes, Error, TEXT("%s is not a pump; the game's valve has changed class"), *Part.Asset);
            (Part.Asset == TEXT("Hypervalve") ? ValveClass : OverflowClass) = Buildable;
            if (IsOverflow(Defaults) && CarriedThresholdProperty())
            {
                CarriedThresholdProperty()->SetPropertyFlags(CPF_SaveGame);
                CarriedThresholdProperty()->SetPropertyValue_InContainer(Defaults, -1.f);
            }
            // Our window, should anything open the building's own (ValveUse opens it on use).
            if (const auto *Widget = FindFProperty<FSoftClassProperty>(AFGBuildable::StaticClass(), TEXT("mInteractWidgetSoftClass")))
                Widget->SetPropertyValue_InContainer(Defaults, FSoftObjectPtr(UHyperpipesFlowWidget::StaticClass()));
        }
        SetText(Defaults, TEXT("mDisplayName"), Part.Name);
        SetText(Defaults, TEXT("mDescription"), Part.Description);
        // New parts copy only the properties on a list made when the class loaded, before the changes above.
        if (auto *Blueprint = Cast<UBlueprintGeneratedClass>(Buildable))
            Blueprint->UpdateCustomPropertyListForPostConstruction();
        Descriptor->GetDefaultObject<UHyperpipesDescriptor>()->Setup(Buildable, VanillaDescriptor ? VanillaDescriptor->GetDefaultObject() : nullptr,
                                                                     Part.Name, Part.Description, Order + 1, Icon(Part.Asset));
        Recipe->GetDefaultObject<UHyperpipesRecipe>()->Setup(Descriptor, Part.Cost);
        HyperCosts::Add(Recipe, EarlyBuild[Order]);
        Unlocks[Part.Research]->Add(Recipe);
        UE_LOG(LogHyperpipes, Display, TEXT("%s: %.0f m³/min"), *Part.Name.ToString(), Part.PerMinute);
    }
}

// Settings onto the classes (limits, capacities, descriptions), then onto World's tier pipes; buffers take theirs on
// their next tick (KeepBufferLimit). Flux pipes keep their own limits.
void ApplySettings(const float (&Wanted)[SettingCount], UWorld *World)
{
    for (int32 Index = 0; Index < SettingCount; ++Index)
    {
        const float Step = Index < Tiers ? 100.f : 10.f;
        CurrentSettings[Index] = FMath::Clamp(FMath::RoundToFloat(Wanted[Index] / Step) * Step, SettingMin[Index], SettingMax[Index]);
    }
    for (int32 Tier = 0; Tier < Tiers; ++Tier)
        if (const TPair<UClass *, UClass *> *Classes = PartClasses.Find(FString::Printf(TEXT("HyperpipeMk%d"), Tier + 1)))
        {
            const float Limit = CurrentSettings[Tier] / 60.f;
            Limits.Add(Classes->Key, Limit);
            Classes->Key->GetDefaultObject<AFGBuildablePipeline>()->mFlowLimit = Limit;
            SetText(Classes->Key->GetDefaultObject(), TEXT("mDescription"), PipeInfo(CurrentSettings[Tier]));
            Classes->Value->GetDefaultObject<UHyperpipesDescriptor>()->SetDescription(PipeInfo(CurrentSettings[Tier]));
            if (Schematics[Tier])
                Schematics[Tier]->GetDefaultObject<UHyperpipesSchematic>()->SetDescription(ResearchInfo(Tier, CurrentSettings[Tier]));
        }
    for (int32 Buffer = 0; Buffer < Buffers; ++Buffer)
        if (const TPair<UClass *, UClass *> *Classes = PartClasses.Find(BufferAssets[Buffer]))
        {
            const float Capacity = CurrentSettings[Tiers + Buffer];
            Capacities.Add(Classes->Key, Capacity);
            if (CapacityProperty())
                CapacityProperty()->SetPropertyValue_InContainer(Classes->Key->GetDefaultObject(), Capacity);
            SetText(Classes->Key->GetDefaultObject(), TEXT("mDescription"), BufferInfo(Buffer, Capacity));
            Classes->Value->GetDefaultObject<UHyperpipesDescriptor>()->SetDescription(BufferInfo(Buffer, Capacity));
        }
    if (World)
        for (TActorIterator<AFGBuildablePipeline> It(World); It; ++It)
            if (const float *Limit = IsFlux(*It) ? nullptr : LimitOf(*It))
                ApplyLimit(*It, *Limit);
    UE_LOG(LogHyperpipes, Display, TEXT("Settings: Mk.1-6 %.0f %.0f %.0f %.0f %.0f %.0f m³/min, buffers %.0f and %.0f m³"), CurrentSettings[0], CurrentSettings[1],
           CurrentSettings[2], CurrentSettings[3], CurrentSettings[4], CurrentSettings[5], CurrentSettings[6], CurrentSettings[7]);
}

float SettingValue(const FVariant &Value, const FString &Key, float Default)
{
    switch (Value.GetType())
    {
    case EVariantTypes::Float: return Value.GetValue<float>();
    case EVariantTypes::Double: return float(Value.GetValue<double>());
    case EVariantTypes::Int32: return float(Value.GetValue<int32>());
    default: UE_LOG(LogHyperpipes, Warning, TEXT("%s has an unexpected value type; using the default"), *Key);
    }
    return Default;
}

// A setting from the game mode's options, where SML keeps the save's session settings
// ("?SessionSettings=Id=Value,Id=Value"); missing means the default (as Hyperbelt reads its own).
float SettingFromOptions(const FString &Options, const FString &Key, float Default)
{
    const FString Prefix = Key + TEXT("=");
    TArray<FString> Entries;
    UGameplayStatics::ParseOption(Options, USessionSettingsManager::SessionSettingsOption).ParseIntoArray(Entries, TEXT(","));
    for (const FString &Entry : Entries)
        if (Entry.StartsWith(Prefix))
            return SettingValue(USessionSettingsManager::StringToVariant(Entry.RightChop(Prefix.Len())), Key, Default);
    return Default;
}

// The shared Hyper build menu tab. Hyperbelt, Hyperpipes and Hyperspawner each define one and each takes the first of
// these that is loaded, so every installed mod lands in the same tab. Keep this list the same in all three mods.
constexpr float HyperTabPriority = 3.5f;  // between Logistics (3) and Organization (4)
const TCHAR *const HyperTabKey = TEXT("HyperTab");
UClass *HyperTab()
{
    for (const TCHAR *Path : {TEXT("/Script/Hyperbelt.HyperbeltHyperCategory"), TEXT("/Script/Hyperpipes.HyperpipesHyperCategory"),
                              TEXT("/Script/Hyperspawner.HyperspawnerHyperCategory")})
        if (UClass *Tab = FindObject<UClass>(nullptr, Path))
            return Tab;
    return UHyperpipesHyperCategory::StaticClass();
}
UConfigPropertyBool *HyperTabSetting(const UGameInstance *Instance)
{
    auto *Manager = Instance ? Instance->GetSubsystem<UConfigManager>() : nullptr;
    auto *Root = Manager ? Manager->GetConfigurationRootSection(FConfigId{TEXT("Hyperpipes"), FString()}) : nullptr;
    auto *Found = Root ? Root->SectionProperties.Find(HyperTabKey) : nullptr;
    return Found ? Cast<UConfigPropertyBool>(*Found) : nullptr;
}
} // namespace

void UHyperpipesDescriptor::Setup(UClass *Buildable, const UObject *VanillaDescriptor, const FText &Name, const FText &Description, int32 Order, UTexture2D *Icon)
{
    mSmallIcon = mPersistentBigIcon = Icon;
    mBuildableClass = Buildable;
    mUseDisplayNameAndDescription = true;
    mDisplayName = Name;
    mDescription = Description;
    if (!VanillaDescriptor)
        return;
    // The vanilla part's build menu place, then into our own section just after its vanilla one.
    for (const TCHAR *Property : {TEXT("mCategory"), TEXT("mSubCategories"), TEXT("mMenuPriority")})
        CopyProperty(UFGItemDescriptor::StaticClass(), Property, VanillaDescriptor, this);
    mMenuPriority = Order;
    if (!mSubCategories.IsEmpty() && mSubCategories[0])
    {
        UHyperpipesSubCategory::Follow(mSubCategories[0]);
        mSubCategories = {Buildable->IsChildOf<AFGBuildablePipeline>() ? UHyperpipesSubCategory::StaticClass() : UHyperpipesFittingsSubCategory::StaticClass()};
    }
    InlineCategory = mCategory;
}
void UHyperpipesDescriptor::PlaceInMenu(bool InHyperTab)
{
    if (InlineCategory)
        mCategory = InHyperTab ? HyperTab() : InlineCategory.Get();
}

UHyperpipesSubCategory::UHyperpipesSubCategory() { mDisplayName = NSLOCTEXT("Hyperpipes", "Section", "Hyperpipes"); }
UHyperpipesFittingsSubCategory::UHyperpipesFittingsSubCategory() { mDisplayName = NSLOCTEXT("Hyperpipes", "SectionFittings", "Hyperpipe Fittings"); }
void UHyperpipesSubCategory::Follow(TSubclassOf<UFGCategory> Vanilla)
{
    // The menu sorts sections by priority, lowest first; a hair above the vanilla section puts ours straight after it.
    // ponytail: assumes no vanilla section sits within 0.01 of another (as Hyperbelt).
    const float After = Vanilla.GetDefaultObject()->GetMenuPriorityFromInstance();
    GetMutableDefault<UHyperpipesSubCategory>()->mMenuPriority = After + 0.01f;
    GetMutableDefault<UHyperpipesFittingsSubCategory>()->mMenuPriority = After + 0.02f;
}
void UHyperpipesSubCategory::Place(bool InHyperTab)
{
    // Order in the Hyper tab: Hyperbelt's Hyperbelts (1) and Hyperlifts (2), Hyperpipes (3) and its fittings (3.5), then the other mods' (10 on).
    float &Priority = GetMutableDefault<UHyperpipesSubCategory>()->mMenuPriority;
    static const float Inline = Priority;  // Follow's, kept for switching back
    Priority = InHyperTab ? 3.f : Inline;
    GetMutableDefault<UHyperpipesFittingsSubCategory>()->mMenuPriority = InHyperTab ? 3.5f : Inline + 0.01f;
}

UHyperpipesHyperCategory::UHyperpipesHyperCategory()
{
    mDisplayName = NSLOCTEXT("Hyperpipes", "HyperTab", "Hyper");
    mMenuPriority = HyperTabPriority;
    if (auto *Texture = LoadObject<UTexture2D>(nullptr, TEXT("/Hyperpipes/Icon_HyperCategory.Icon_HyperCategory"), nullptr, LOAD_NoWarn))
        mCategoryIcon = FSlateImageBrush(Texture, FVector2D(128, 128));
}

UHyperpipesConfig::UHyperpipesConfig()
{
    ConfigId = FConfigId{TEXT("Hyperpipes"), FString()};
    DisplayName = NSLOCTEXT("Hyperpipes", "ConfigName", "Hyperpipes");
    Description = NSLOCTEXT("Hyperpipes", "ConfigDescription", "Your own game's preferences; they change nothing for other players.");
    // SML only draws its Blueprint property classes (the native ones draw an empty panel), as Teleport Logistics found.
    static ConstructorHelpers::FClassFinder<UConfigPropertySection> SectionClass(TEXT("/SML/Interface/UI/Menu/Mods/ConfigProperties/BP_ConfigPropertySection"));
    static ConstructorHelpers::FClassFinder<UConfigPropertyBool> BoolClass(TEXT("/SML/Interface/UI/Menu/Mods/ConfigProperties/BP_ConfigPropertyBool"));
    auto *Section = Cast<UConfigPropertySection>(CreateDefaultSubobject(TEXT("RootSection"), UConfigPropertySection::StaticClass(),
                                                                         SectionClass.Succeeded() ? SectionClass.Class.Get() : UConfigPropertySection::StaticClass(), true, false));
    if (auto *Layout = Cast<UCP_Section>(Section))
        Layout->WidgetType = ECP_SectionWidgetType::CPS_Vertical;
    // Owned by the section, not by this: SML copies only what the section owns, and a setting finds its way to SML's save
    // through its owners. As this config's own subobject it changed for the session but was never saved.
    auto *Tab = NewObject<UConfigPropertyBool>(Section, BoolClass.Succeeded() ? BoolClass.Class.Get() : UConfigPropertyBool::StaticClass(),
                                               TEXT("HyperTab"), Section->GetMaskedFlags(RF_PropagateToSubObjects));
    Tab->DisplayName = NSLOCTEXT("Hyperpipes", "HyperTabName", "Show in the Hyper build menu tab");
    Tab->Tooltip = NSLOCTEXT("Hyperpipes", "HyperTabTip",
                             "Off: Hyperpipes sit in the Logistics tab, just after the vanilla pipelines.\n\nOn: they move to their own Hyper "
                             "tab, which the other Hyper mods share when installed.");
    Tab->DefaultValue = Tab->Value = false;
    Section->SectionProperties.Add(HyperTabKey, Tab);
    RootSection = Section;
}

UHyperpipesRecipe::UHyperpipesRecipe()
{
    mManufactoringDuration = 1;
    mProducedIn.Add(TSoftClassPtr<UObject>(FSoftObjectPath(TEXT("/Game/FactoryGame/Equipment/BuildGun/BP_BuildGun.BP_BuildGun_C"))));
}

UHyperpipesSchematic::UHyperpipesSchematic()
{
    mType = ESchematicType::EST_MAM;
    mTimeToComplete = 3.f;
    mUnlocks.Add(CreateDefaultSubobject<UHyperpipesUnlock>(TEXT("Recipes")));
}

void UHyperpipesSchematic::Setup(const FText &Name, const FText &Description, const TArray<FItemAmount> &Cost, UTexture2D *Icon)
{
    mDisplayName = Name;
    mDescription = Description;
    mCost = Cost;
    mSmallSchematicIcon = Icon;
    mSchematicIcon.SetResourceObject(Icon);
    mSchematicIcon.ImageSize = FVector2D(256.f, 256.f);
}

UHyperpipesGameInstanceModule::UHyperpipesGameInstanceModule()
{
    bRootModule = true;
    RemoteCallObjects.Add(UHyperpipesRemoteCallObject::StaticClass());
    ModConfigurations.Add(UHyperpipesConfig::StaticClass());
}

void UHyperpipesGameInstanceModule::PlaceInMenu()
{
    const UConfigPropertyBool *Setting = HyperTabSetting(GetGameInstance());
    const bool InTab = Setting && Setting->Value;
    for (TObjectIterator<UClass> It; It; ++It)
        if (It->IsChildOf<UHyperpipesDescriptor>())
            It->GetDefaultObject<UHyperpipesDescriptor>()->PlaceInMenu(InTab);
    UHyperpipesSubCategory::Place(InTab);
    UE_LOG(LogHyperpipes, Display, TEXT("Build menu: %s (tab %s)"), InTab ? TEXT("Hyper tab") : TEXT("inline"), *GetNameSafe(HyperTab()));
}

void UHyperpipesGameInstanceModule::DispatchLifecycleEvent(ELifecyclePhase Phase)
{
    if (Phase == ELifecyclePhase::CONSTRUCTION)
    {
        // Costs go on in this first phase, before ContentLib's recipe and schematic patches (its Blueprint module applies them in
        // this same phase, and SML runs C++ modules first). Any later and ours would overwrite them.
        SetUp();
        ApplySettings(DefaultSettings, nullptr);
    }
    if (Phase == ELifecyclePhase::INITIALIZATION)
        SessionSettings.Add(HyperCosts::Create(this, CostsKey, UHyperpipesSettingsCategory::StaticClass(), float(SettingCount),
            NSLOCTEXT("Hyperpipes", "CostsName", "Research and build costs"),
            NSLOCTEXT("Hyperpipes", "CostsTip", "What this mod's research and buildings cost in this save. Applies straight away.\n\nStandard: the normal costs.\n\nEarly game: "
                                "parts you can make much sooner.\n\nFree: no parts needed. Research is still done in order.\n\nDismantling gives "
                                "back what a building costs at the time, not what you paid."),
            {NSLOCTEXT("Hyperpipes", "CostsStandard", "Standard"), NSLOCTEXT("Hyperpipes", "CostsEarly", "Early game"), NSLOCTEXT("Hyperpipes", "CostsFree", "Free")}));
    if (Phase == ELifecyclePhase::INITIALIZATION)
        // One slider per setting under pause menu > Mod Savegame Settings (and on the new game screen); SML stores them in
        // the save. Registered by Super below.
        for (int32 Index = 0; Index < SettingCount; ++Index)
        {
            auto *Setting = NewObject<USMLSessionSetting>(this, *FString::Printf(TEXT("Setting%d"), Index));
            Setting->StrId = SettingKey(Index);
            Setting->DisplayName = Index < Tiers ? FText::Format(NSLOCTEXT("Hyperpipes", "LimitName", "Mk.{0} pipe flow (m³ per minute)"), Index + 1)
                                   : Index == Tiers ? NSLOCTEXT("Hyperpipes", "BufferCapacityName", "Hyper Fluid Buffer capacity (m³)")
                                                    : NSLOCTEXT("Hyperpipes", "IndustrialCapacityName", "Hyper Industrial Fluid Buffer capacity (m³)");
            Setting->ToolTip = Index < Tiers ? NSLOCTEXT("Hyperpipes", "LimitTip",
                                                         "How much fluid this tier carries per minute in this save, rounded to the nearest 100. Applies to every "
                                                         "pipe of the tier straight away. Hyperjunctions, the Hyperpump and the Hyper buffers take up to 60,000.")
                                             : NSLOCTEXT("Hyperpipes", "CapacityTip",
                                                         "How much fluid each of these buffers holds in this save, rounded to the nearest 10. Applies to every one "
                                                         "straight away; lowering it spills whatever no longer fits.");
            Setting->WidgetsToCreate = {FSettingsWidgetLocationDescriptor(UHyperpipesSettingsCategory::StaticClass(),
                                                                          UHyperpipesSettingsCategory::StaticClass(), nullptr, float(Index))};
            Setting->ApplyType = UFGUserSettingApplyType::StaticClass();
            auto *Slider = NewObject<UFGUserSetting_Slider>(Setting);
            Slider->MinValue = Slider->MinDisplayValue = SettingMin[Index];
            Slider->MaxValue = Slider->MaxDisplayValue = SettingMax[Index];
            Slider->MaxFractionalDigits = 0;
            Slider->DefaultSliderValue = DefaultSettings[Index];
            Setting->ValueSelector = Slider;
            SessionSettings.Add(Setting);
        }
    Super::DispatchLifecycleEvent(Phase);
    if (Phase == ELifecyclePhase::POST_INITIALIZATION)
    {
        // Every mod's tab class exists by now, so HyperTab() picks the same one in all three.
        if (auto *Tab = HyperTabSetting(GetGameInstance()))
            Tab->OnPropertyValueChanged.AddUniqueDynamic(this, &UHyperpipesGameInstanceModule::PlaceInMenu);
        PlaceInMenu();
    }
    if (Phase != ELifecyclePhase::INITIALIZATION)
        return;
    // Every time a world's game mode starts (the server's; clients get the host's from AHyperpipesSubsystem): this save's
    // settings, before its pipes start moving fluid.
    FGameModeEvents::GameModeInitializedEvent.AddWeakLambda(this, [](AGameModeBase *GameMode) {
        float Values[SettingCount];
        for (int32 Index = 0; Index < SettingCount; ++Index)
            Values[Index] = SettingFromOptions(GameMode->OptionsString, SettingKey(Index), DefaultSettings[Index]);
        ApplySettings(Values, GameMode->GetWorld());
    });
#if !WITH_EDITOR
    GiveMaterialsBuildEffects();
    if (!IsRunningDedicatedServer())
        FHyperpipesBuildEffect::Hook();
    LoadLooks();
    // Our classes only: vanilla pipes, junctions and pumps keep vanilla behaviour.
    SUBSCRIBE_METHOD_VIRTUAL_AFTER(AFGBuildablePipeline::BeginPlay, GetMutableDefault<AFGBuildablePipeline>(), [](AFGBuildablePipeline *Pipe) {
        const float *Limit = LimitOf(Pipe);
        if (!Limit)
            return;
        const float Own = OwnLimit(Pipe);
        const AHyperpipesSubsystem *Store = IsFlux(Pipe) ? AHyperpipesSubsystem::Get(Pipe) : nullptr;
        if (const float *Known = Store ? Store->Find(Pipe) : nullptr)
            Limit = Known;
        else if (Own > 0.f) // from a blueprint; recorded on the next tick (LoadStoredBlueprint, below)
            Limit = &Own;
        VanillaVolume.Add(Pipe, Pipe->GetFluidBox()->MaxContent);
        Size(Pipe, *Limit);
    });
    // One body for every hologram of ours, as none has a construct of its own. It runs before the old part is dismantled.
    SUBSCRIBE_METHOD_VIRTUAL_AFTER(AFGBuildableHologram::Construct, GetMutableDefault<AFGPipelineJunctionHologram>(),
                                   [](AActor *const &Built, AFGBuildableHologram *Hologram, TArray<AActor *> &, FNetConstructionID) {
                                       CarryOver(Cast<AFGBuildableFactory>(Hologram->GetUpgradedActor()), Cast<AFGBuildableFactory>(Built));
                                   });
    SUBSCRIBE_METHOD_VIRTUAL(AFGBuildable::OnUse_Implementation, GetMutableDefault<AFGBuildablePipeline>(), &FluxUse);
    SUBSCRIBE_METHOD_VIRTUAL(AFGBuildable::GetLookAtDecription_Implementation, GetMutableDefault<AFGBuildablePipeline>(), &FluxLookAt);
    SUBSCRIBE_METHOD_VIRTUAL(AFGBuildable::OnUse_Implementation, GetMutableDefault<AFGBuildablePipelinePump>(), &ValveUse);
    // A Flux pipe split by a junction, or merged, keeps its limit.
    SUBSCRIBE_METHOD_AFTER(AFGBuildablePipeline::Split, [](const TArray<AFGBuildablePipeline *> &Pieces, AFGBuildablePipeline *From, float, bool, AActor *) {
        if (AHyperpipesSubsystem *Store = AHyperpipesSubsystem::Get(From))
            for (AFGBuildablePipeline *Piece : Pieces)
                Store->Inherit(From, Piece);
    });
    SUBSCRIBE_METHOD_AFTER(AFGBuildablePipeline::Merge, [](AFGBuildablePipeline *const &Merged, TArray<AFGBuildablePipeline *> From, AActor *) {
        if (AHyperpipesSubsystem *Store = Merged && From.Num() ? AHyperpipesSubsystem::Get(Merged) : nullptr)
            Store->Inherit(From[0], Merged);
    });
    // The game's "constructed" event doesn't fire for what a blueprint places, or loads into the designer.
    SUBSCRIBE_METHOD_AFTER(AFGBlueprintSubsystem::LoadStoredBlueprint,
                           [](AFGBlueprintSubsystem *Self, UFGBlueprintDescriptor *, const FTransform &, TArray<AFGBuildable *> &Spawned, bool bPreviewWorld,
                              AFGBuildableBlueprintDesigner *, APawn *, AFGBlueprintProxy *, const TFunction<void(AFGBuildable *, int32)> &, const TFunction<void()> &) {
                               if (AHyperpipesSubsystem *Store = bPreviewWorld ? nullptr : AHyperpipesSubsystem::Get(Self))
                                   for (AFGBuildable *Buildable : Spawned)
                                       Store->Queue(Buildable);
                           });
    // Junctions and pumps (the pump's BeginPlay calls this first, then KeepPumpLimit fixes its limit each tick).
    SUBSCRIBE_METHOD_VIRTUAL(AFGBuildablePipelineAttachment::BeginPlay, GetMutableDefault<AFGBuildablePipelineJunction>(),
                             [](TCallScope<void (*)(AFGBuildablePipelineAttachment *)> &, AFGBuildablePipelineAttachment *Attachment) { Dress(Attachment); });
    SUBSCRIBE_METHOD_VIRTUAL_AFTER(AFGBuildablePipelineAttachment::BeginPlay, GetMutableDefault<AFGBuildablePipelineJunction>(),
                                   [](AFGBuildablePipelineAttachment *Attachment) {
                                       if (const float *Limit = LimitOf(Attachment))
                                           Scale(*Attachment->GetFluidBox(), *Limit, AttachmentVolume(Attachment));
                                       if (IsOverflow(Attachment))
                                           Openings.Add(Cast<AFGBuildablePipelinePump>(Attachment), 0.f);
                                       if (IsValve(Attachment))
                                           AdoptValve(Cast<AFGBuildablePipelinePump>(Attachment));
                                   });
    SUBSCRIBE_METHOD_VIRTUAL(AFGBuildablePipeReservoir::BeginPlay, GetMutableDefault<AFGBuildablePipeReservoir>(),
                             [](TCallScope<void (*)(AFGBuildablePipeReservoir *)> &, AFGBuildablePipeReservoir *Buffer) { Dress(Buffer); });
    // Buffers: our limit after BeginPlay and after each tick, in case the game puts its own back (as the pump does).
    SUBSCRIBE_METHOD_VIRTUAL_AFTER(AFGBuildablePipeReservoir::BeginPlay, GetMutableDefault<AFGBuildablePipeReservoir>(),
                                   [](AFGBuildablePipeReservoir *Buffer) { KeepBufferLimit(Buffer); });
    SUBSCRIBE_METHOD_VIRTUAL_AFTER(AFGBuildablePipeReservoir::Factory_Tick, GetMutableDefault<AFGBuildablePipeReservoir>(),
                                   [](AFGBuildablePipeReservoir *Buffer, float) { KeepBufferLimit(Buffer); });
    SUBSCRIBE_METHOD_VIRTUAL_AFTER(AFGBuildablePipelinePump::Factory_Tick, GetMutableDefault<AFGBuildablePipelinePump>(),
                                   [](AFGBuildablePipelinePump *Pump, float Dt) { KeepPumpLimit(Pump, Dt); });
#endif
}

UHyperpipesWorldModule::UHyperpipesWorldModule()
{
    bRootModule = true;
    ModSubsystems.Add(AHyperpipesSubsystem::StaticClass());
}

void UHyperpipesWorldModule::DispatchLifecycleEvent(ELifecyclePhase Phase)
{
    if (Phase == ELifecyclePhase::CONSTRUCTION)
    {
        // Before SML registers this module's content: the MAM tree and its researches.
        if (UClass *Tree = Load(TEXT("ResearchTree_Hyperpipes")))
        {
            mResearchTrees.AddUnique(Tree);
            if (UTexture2D *TreeIcon = Icon(TEXT("HyperpipesResearch")))
                if (auto *Brush = FindFProperty<FStructProperty>(UFGResearchTree::StaticClass(), TEXT("mResearchTreeIcon")))
                {
                    FSlateBrush *Value = Brush->ContainerPtrToValuePtr<FSlateBrush>(Tree->GetDefaultObject());
                    Value->SetResourceObject(TreeIcon);
                    Value->ImageSize = FVector2D(256.f, 256.f);
                }
        }
        else
            UE_LOG(LogHyperpipes, Error, TEXT("Could not load the Hyperpipes research tree; nothing can be unlocked"));
        for (int32 Tier = 1; Tier <= Kinds; ++Tier)
            if (UClass *Schematic = Load(FString::Printf(TEXT("Research_HyperpipeMk%d"), Tier)))
                mSchematics.AddUnique(Schematic);
    }
    Super::DispatchLifecycleEvent(Phase);
}

#if HYPERPIPES_SELFTEST
#include "SelfTest.inl"
#endif

AHyperpipesSubsystem::AHyperpipesSubsystem()
{
    ReplicationPolicy = ESubsystemReplicationPolicy::SpawnOnServer_Replicate;
}

AHyperpipesSubsystem *AHyperpipesSubsystem::Get(const UObject *Context)
{
    UWorld *World = Context ? Context->GetWorld() : nullptr;
    USubsystemActorManager *Manager = World ? World->GetSubsystem<USubsystemActorManager>() : nullptr;
    return Manager ? Manager->GetSubsystemActor<AHyperpipesSubsystem>() : nullptr;
}

void AHyperpipesJunctionHologram::GetLifetimeReplicatedProps(TArray<FLifetimeProperty> &OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AHyperpipesJunctionHologram, mUpgradeTarget);
}
bool AHyperpipesJunctionHologram::IsValidHitResult(const FHitResult &Hit) const { return UpgradeTarget(Hit, mBuildClass) || Super::IsValidHitResult(Hit); }
bool AHyperpipesJunctionHologram::TryUpgrade(const FHitResult &Hit)
{
    if (!Aim(this, mUpgradeTarget, UpgradeTarget(Hit, mBuildClass)))
        return false;
    // Not also into the pipe aimed at just before.
    mSnappedPipe = nullptr;
    mSnappedConnectionComponent = nullptr;
    return true;
}
void AHyperpipesJunctionHologram::CheckValidPlacement()
{
    if (mUpgradeTarget)
        AFGBuildableHologram::CheckValidPlacement();
    else
        Super::CheckValidPlacement();
}

void AHyperpipesValveHologram::GetLifetimeReplicatedProps(TArray<FLifetimeProperty> &OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AHyperpipesValveHologram, mUpgradeTarget);
}
bool AHyperpipesValveHologram::IsValidHitResult(const FHitResult &Hit) const { return UpgradeTarget(Hit, mBuildClass) || Super::IsValidHitResult(Hit); }
bool AHyperpipesValveHologram::TryUpgrade(const FHitResult &Hit)
{
    if (!Aim(this, mUpgradeTarget, UpgradeTarget(Hit, mBuildClass)))
        return false;
    // Not also into the pipe aimed at just before.
    mSnappedPipe = nullptr;
    mSnappedConnectionComponent = nullptr;
    return true;
}
void AHyperpipesValveHologram::CheckValidPlacement()
{
    if (mUpgradeTarget)
        AFGBuildableHologram::CheckValidPlacement();
    else
        Super::CheckValidPlacement();
}

void AHyperpipesBufferHologram::GetLifetimeReplicatedProps(TArray<FLifetimeProperty> &OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AHyperpipesBufferHologram, mUpgradeTarget);
}
bool AHyperpipesBufferHologram::IsValidHitResult(const FHitResult &Hit) const { return (!OnTop(Hit) && UpgradeTarget(Hit, mBuildClass)) || Super::IsValidHitResult(Hit); }
bool AHyperpipesBufferHologram::TryUpgrade(const FHitResult &Hit)
{
    return Aim(this, mUpgradeTarget, (OnTop(Hit) ? nullptr : UpgradeTarget(Hit, mBuildClass)));
}

void AHyperpipesSubsystem::GetLifetimeReplicatedProps(TArray<FLifetimeProperty> &OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AHyperpipesSubsystem, Shown);
    DOREPLIFETIME(AHyperpipesSubsystem, Settings);
    DOREPLIFETIME(AHyperpipesSubsystem, ValvesShown);
}

void AHyperpipesSubsystem::BeginPlay()
{
    Super::BeginPlay();
    if (!HasAuthority())
        return;
    if (AFGBuildableSubsystem *Buildables = AFGBuildableSubsystem::Get(GetWorld()))
        Buildables->BuildableConstructedGlobalDelegate.AddDynamic(this, &AHyperpipesSubsystem::OnBuilt);
    if (USessionSettingsManager *Manager = GetWorld()->GetSubsystem<USessionSettingsManager>())
        for (int32 Index = 0; Index < SettingCount; ++Index)
            Manager->SubscribeToOptionUpdate(SettingKey(Index), FOnOptionUpdated::CreateUObject(this, &AHyperpipesSubsystem::OnSetting));
    Settings = TArray<float>(CurrentSettings, SettingCount);
    Records.RemoveAll([](const FHyperpipesRecord &Record) { return !IsValid(Record.Pipe); });
    Valves.RemoveAll([](const FHyperpipesValveRecord &Record) { return !IsValid(Record.Valve); });
    for (TActorIterator<AFGBuildablePipeline> It(GetWorld()); It; ++It)
        if (const float *Known = Find(*It)) // a pipe that began play before the saved records were read has Mk.1's limit
            ApplyLimit(*It, *Known);
        else
            Place(*It);
    Publish();
    UE_LOG(LogHyperpipes, Display, TEXT("%d Flux pipes on record"), Records.Num());
#if HYPERPIPES_SELFTEST
    GetWorldTimerManager().SetTimer(TestTimer, FTimerDelegate::CreateWeakLambda(this, [this] { FHyperpipesSelfTest::Run(this); }), 5.f, false);
#endif
}

void AHyperpipesSubsystem::OnSetting(FString Id, FVariant Value)
{
    for (int32 Index = 0; Index < SettingCount; ++Index)
        if (Id == SettingKey(Index))
            CurrentSettings[Index] = SettingValue(Value, Id, CurrentSettings[Index]);
    // A dragged slider reports many values a second: each change restarts the timer, so a burst applies once.
    GetWorldTimerManager().SetTimer(SettingsTimer, FTimerDelegate::CreateWeakLambda(this, [this] {
        float Values[SettingCount];
        FMemory::Memcpy(Values, CurrentSettings, sizeof(Values));
        ApplySettings(Values, GetWorld());
        Settings = TArray<float>(CurrentSettings, SettingCount);
    }), 0.25f, false);
}

// Clients: the host's settings.
void AHyperpipesSubsystem::OnRep_Settings()
{
    if (Settings.Num() != SettingCount)
        return;
    float Values[SettingCount];
    for (int32 Index = 0; Index < SettingCount; ++Index)
        Values[Index] = Settings[Index];
    ApplySettings(Values, GetWorld());
}

void AHyperpipesSubsystem::PreSaveGame_Implementation(int32, int32)
{
    Records.RemoveAll([](const FHyperpipesRecord &Record) { return !IsValid(Record.Pipe); });
    Valves.RemoveAll([](const FHyperpipesValveRecord &Record) { return !IsValid(Record.Valve); });
}

// ponytail: linear scan every tick per Hyper Valve; index by valve if saves with hundreds of them tick slowly.
const FHyperpipesValveRecord *AHyperpipesSubsystem::FindValve(const AFGBuildablePipelinePump *Valve) const
{
    for (const TArray<FHyperpipesValveRecord> *List : {&Valves, &ValvesShown})
        for (const FHyperpipesValveRecord &Record : *List)
            if (Record.Valve == Valve)
                return &Record;
    return nullptr;
}

void AHyperpipesSubsystem::SetValve(AFGBuildablePipelinePump *Valve, float PerMinute, float ThresholdPercent)
{
    if (!HasAuthority() || !IsValid(Valve) || !IsValve(Valve) || !FMath::IsFinite(PerMinute) || !FMath::IsFinite(ThresholdPercent))
        return;
    FHyperpipesValveRecord *Known = Valves.FindByPredicate([Valve](const FHyperpipesValveRecord &Record) { return Record.Valve == Valve; });
    if (!Known)
    {
        Known = &Valves.AddDefaulted_GetRef();
        Known->Valve = Valve;
    }
    Known->Limit = FMath::RoundToFloat(FMath::Clamp(PerMinute, 0.f, AttachmentPerMinute)) / 60.f;
    if (IsOverflow(Valve) && ThresholdPercent >= 0.f)
        Known->Threshold = FMath::RoundToFloat(FMath::Min(ThresholdPercent, 100.f)) / 100.f;
    UE_LOG(LogHyperpipes, Display, TEXT("%s set to %.0f m³/min, opens at %.0f%%"), *Valve->GetName(), Known->Limit * 60.f, ValveThreshold(Known) * 100.f);
    Publish();
}

// ponytail: linear scans; index by pipe if saves with thousands of Flux pipes load slowly.
const float *AHyperpipesSubsystem::Find(const AFGBuildablePipeline *Pipe) const
{
    // A destroyed pipe's address can be handed to a new one; records name the pipe itself, and dead ones are pruned.
    for (const TArray<FHyperpipesRecord> *List : {&Records, &Shown})
        for (const FHyperpipesRecord &Record : *List)
            if (Record.Pipe == Pipe)
                return &Record.Limit;
    return nullptr;
}

void AHyperpipesSubsystem::Record(AFGBuildablePipeline *Pipe, float Limit)
{
    for (FHyperpipesRecord &Known : Records)
        if (Known.Pipe == Pipe)
        {
            Known.Limit = Limit;
            ApplyLimit(Pipe, Limit);
            return;
        }
    FHyperpipesRecord New;
    New.Pipe = Pipe;
    New.Limit = Limit;
    Records.Add(New);
    ApplyLimit(Pipe, Limit);
}

void AHyperpipesSubsystem::Publish()
{
    TArray<FHyperpipesRecord> Now;
    for (const FHyperpipesRecord &Record : Records)
        // One at the default limit is what a client shows without a record.
        if (IsValid(Record.Pipe) && !FMath::IsNearlyEqual(Record.Limit, *LimitOf(Record.Pipe), .001f) && Now.Num() < 2048)
            Now.Add(Record);
    if (Now != Shown)
        Shown = MoveTemp(Now);
    TArray<FHyperpipesValveRecord> NowValves;
    for (const FHyperpipesValveRecord &Record : Valves)
        if (IsValid(Record.Valve) && NowValves.Num() < 2048)
            NowValves.Add(Record);
    if (NowValves != ValvesShown)
        ValvesShown = MoveTemp(NowValves);
}

float AHyperpipesSubsystem::NewRunLimit(const FPlayerInfoHandle &Player) const
{
    for (const FHyperpipesPlayerLimit &Entry : PlayerLimits)
        if (Entry.Player.IsSameAccount(Player))
            return Entry.Limit;
    return FluxLimit > 0.f ? FluxLimit : TierPerMinute[0] / 60.f;
}

void AHyperpipesSubsystem::Remember(const FPlayerInfoHandle &Player, float PerMinute)
{
    if (!HasAuthority() || !FMath::IsFinite(PerMinute))
        return;
    const float Limit = ToFluxLimit(PerMinute);
    if (!Player.IsValid())
    {
        FluxLimit = Limit;
        return;
    }
    FHyperpipesPlayerLimit *Entry = PlayerLimits.FindByPredicate([&](const FHyperpipesPlayerLimit &Known) { return Known.Player.IsSameAccount(Player); });
    if (!Entry)
        Entry = &PlayerLimits.AddDefaulted_GetRef();
    Entry->Player = Player;
    Entry->Limit = Limit;
}

// A Flux pipe with no record: one from a blueprint brings its own limit. A pipe built onto a run takes the run's; a new run
// starts at its builder's last.
void AHyperpipesSubsystem::Place(AFGBuildablePipeline *Pipe)
{
    if (!IsFlux(Pipe) || Find(Pipe))
        return;
    float Limit = OwnLimit(Pipe);
    for (const UFGPipeConnectionComponent *End : Pipe->GetPipeConnections()) // empty while it is still being spawned
        if (const AFGBuildablePipeline *Next = Limit > 0.f ? nullptr : JoinedFlux(End))
        {
            const float *Run = Find(Next);
            Limit = Run ? *Run : OwnLimit(Next); // Next may be from the same blueprint, still waiting its turn
        }
    Record(Pipe, Limit > 0.f ? Limit : NewRunLimit(Pipe->BuiltBy));
}

void AHyperpipesSubsystem::OnBuilt(AFGBuildable *Buildable) { Queue(Buildable); }

void AHyperpipesSubsystem::Queue(AFGBuildable *Built)
{
    auto *Pipe = Cast<AFGBuildablePipeline>(Built);
    if (!HasAuthority() || !IsFlux(Pipe))
        return;
    if (Queued.IsEmpty())
        GetWorldTimerManager().SetTimerForNextTick(this, &AHyperpipesSubsystem::PlaceQueued);
    Queued.Add(Pipe);
}

void AHyperpipesSubsystem::PlaceQueued()
{
    for (const TWeakObjectPtr<AFGBuildablePipeline> &Pipe : Queued)
        if (Pipe.IsValid())
            Place(Pipe.Get());
    Queued.Reset();
    Publish(); // walks every record, so once for a whole blueprint
}

void AHyperpipesSubsystem::Inherit(const AFGBuildablePipeline *From, AFGBuildablePipeline *To)
{
    if (!HasAuthority() || !IsFlux(To))
        return;
    if (const float *Known = Find(From)) // From may be destroyed by now: only its address is compared
        Record(To, *Known);
    else
        Place(To);
    Publish();
}

void AHyperpipesSubsystem::SetRunLimit(AFGBuildablePipeline *Pipe, float PerMinute)
{
    if (!HasAuthority() || !IsValid(Pipe) || !IsFlux(Pipe) || !FMath::IsFinite(PerMinute))
        return;
    const float Limit = ToFluxLimit(PerMinute);
    // The run: every Flux pipe joined end to end with this one. Junctions, pumps, machines and other tiers end it.
    TArray<AFGBuildablePipeline *> Run{Pipe};
    TSet<AFGBuildablePipeline *> Seen{Pipe};
    for (int32 i = 0; i < Run.Num(); ++i)
    {
        Record(Run[i], Limit);
        for (const UFGPipeConnectionComponent *End : Run[i]->GetPipeConnections())
            if (AFGBuildablePipeline *Next = JoinedFlux(End); Next && !Seen.Contains(Next))
            {
                Seen.Add(Next);
                Run.Add(Next);
            }
    }
    Publish();
    UE_LOG(LogHyperpipes, Display, TEXT("Flux run of %d set to %.0f m³/min"), Run.Num(), Limit * 60.f);
}

// Clients: each Flux pipe's limit, for the look-at text, the window and the flow gauge. Runs again as pipes come into range.
void AHyperpipesSubsystem::OnRep_Shown(const TArray<FHyperpipesRecord> &Before)
{
    for (const FHyperpipesRecord &Record : Before) // back at the default, unless it is still listed
        if (IsValid(Record.Pipe))
            ApplyLimit(Record.Pipe, *LimitOf(Record.Pipe));
    for (const FHyperpipesRecord &Record : Shown)
        if (Record.Pipe)
            ApplyLimit(Record.Pipe, Record.Limit);
}

void UHyperpipesRemoteCallObject::GetLifetimeReplicatedProps(TArray<FLifetimeProperty> &OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(UHyperpipesRemoteCallObject, mForceNetField_UHyperpipesRemoteCallObject);
}

void UHyperpipesRemoteCallObject::Server_SetLimit_Implementation(AFGBuildablePipeline *Pipe, float PerMinute)
{
    AHyperpipesSubsystem *Store = AHyperpipesSubsystem::Get(this);
    if (!Store || !IsValid(Pipe) || !IsFlux(Pipe))
        return;
    // The handle the game marks what this player builds with (AFGBuildable::BuiltBy).
    const AFGCharacterPlayer *Player = GetOwnerPlayerCharacter();
    Store->Remember(Player ? Player->GetPlayerInfoHandle() : FPlayerInfoHandle(), PerMinute);
    Store->SetRunLimit(Pipe, PerMinute);
}

void UHyperpipesRemoteCallObject::Server_SetValve_Implementation(AFGBuildablePipelinePump *Valve, float PerMinute, float ThresholdPercent)
{
    if (AHyperpipesSubsystem *Store = AHyperpipesSubsystem::Get(this))
        Store->SetValve(Valve, PerMinute, ThresholdPercent);
}

// The window is Hyperbelt's speed window (same colours, font, buttons and close path), without its plate art.
namespace
{
FLinearColor Hex(const TCHAR *Value) { return FLinearColor(FColor::FromHex(Value)); }
const FLinearColor TextPrimary = Hex(TEXT("E8E8E8")), TextMuted = Hex(TEXT("ADADAD")), FicsitOrange = Hex(TEXT("E8963C"));
const FLinearColor Panel = Hex(TEXT("202021")), PanelRaised = Hex(TEXT("333333"));
// Lighter than the panels, and a darker orange that white text reads on.
const FLinearColor ButtonGrey = Hex(TEXT("414141")), ButtonOrange = Hex(TEXT("8F5015"));
FSlateFontInfo Font(float Size, bool bBold = false)
{
    Size *= .9f;
    static TStrongObjectPtr<UFont> Family(LoadObject<UFont>(nullptr, TEXT("/Game/FactoryGame/Interface/Font/DescriptionText.DescriptionText")));
    return Family.IsValid() ? FSlateFontInfo(Family.Get(), Size, bBold ? TEXT("Bold") : TEXT("Regular"))
                            : FCoreStyle::GetDefaultFontStyle(bBold ? TEXT("Bold") : TEXT("Regular"), Size);
}
TSharedRef<STextBlock> Text(const FText &Value, float Size = 15, FLinearColor Color = TextPrimary, bool bBold = false)
{
    return SNew(STextBlock).Text(Value).Font(Font(Size, bBold)).ColorAndOpacity(Color).AutoWrapText(true);
}
/** A button for the keyboard too: the game never draws the focus, and leaves Enter and Space out of its menus. */
class SHyperpipesButton : public SButton
{
  public:
    virtual FReply OnKeyDown(const FGeometry &Geometry, const FKeyEvent &Key) override
    {
        if (Key.GetKey() != EKeys::Enter && Key.GetKey() != EKeys::SpaceBar)
            return SButton::OnKeyDown(Geometry, Key);
        return Key.IsRepeat() ? FReply::Handled() : ExecuteOnClick();
    }
    virtual int32 OnPaint(const FPaintArgs &Args, const FGeometry &Geometry, const FSlateRect &Culling, FSlateWindowElementList &Out, int32 Layer, const FWidgetStyle &Parent, bool bParentEnabled) const override
    {
        Layer = SButton::OnPaint(Args, Geometry, Culling, Out, Layer, Parent, bParentEnabled);
        // Not after a click.
        if (HasAnyUserFocus().Get(EFocusCause::Cleared) != EFocusCause::Navigation)
            return Layer;
        static const FSlateRoundedBoxBrush Ring(FLinearColor::Transparent, 0.f, FLinearColor::White, 2.f);
        FSlateDrawElement::MakeBox(Out, ++Layer, Geometry.ToPaintGeometry(), &Ring, ESlateDrawEffect::None, FLinearColor::Transparent);
        return Layer;
    }
};
// Shades of the button's own colour, its ButtonColorAndOpacity.
const FButtonStyle &ButtonStyle()
{
    static FButtonStyle Style = [] {
        FButtonStyle V;
        V.SetNormal(FSlateColorBrush(FLinearColor::White));
        V.SetHovered(FSlateColorBrush(FLinearColor(1.5f, 1.5f, 1.5f)));
        V.SetPressed(FSlateColorBrush(FLinearColor(2.2f, 2.2f, 2.2f)));
        V.SetDisabled(FSlateColorBrush(FLinearColor(.4f, .4f, .4f)));
        V.SetNormalPadding(FMargin(10, 5));
        V.SetPressedPadding(FMargin(10, 5));
        return V;
    }();
    return Style;
}
const FEditableTextBoxStyle &InputStyle()
{
    static FEditableTextBoxStyle Style = [] {
        auto V = FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>(TEXT("NormalEditableTextBox"));
        V.SetFont(Font(22)).SetForegroundColor(TextPrimary).SetFocusedForegroundColor(TextPrimary).SetBackgroundColor(FLinearColor::White).SetPadding(FMargin(12, 8));
        V.SetBackgroundImageNormal(FSlateColorBrush(Hex(TEXT("141414"))));
        V.SetBackgroundImageHovered(FSlateColorBrush(Hex(TEXT("202020"))));
        V.SetBackgroundImageFocused(FSlateRoundedBoxBrush(Hex(TEXT("3A2F22")), 0.f, FicsitOrange, 2.f));
        V.SetBackgroundImageReadOnly(FSlateColorBrush(Hex(TEXT("242424"))));
        return V;
    }();
    return Style;
}
TSharedRef<SWidget> Surface(const TSharedRef<SWidget> &Body, FLinearColor Color = Panel, FMargin Padding = FMargin(12))
{
    return SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush(TEXT("GenericWhiteBox"))).BorderBackgroundColor(Color).Padding(Padding)[Body];
}
TSharedRef<SWidget> Action(const FText &Label, TFunction<FReply()> Callback, bool bPrimary = false)
{
    return SNew(SHyperpipesButton)
        .ButtonStyle(&ButtonStyle())
        .ContentPadding(FMargin(10, 5))
        .ButtonColorAndOpacity(bPrimary ? ButtonOrange : ButtonGrey)
        .HAlign(HAlign_Center)
        .OnClicked_Lambda([Callback] { return Callback(); })
            [SNew(SScaleBox).Stretch(EStretch::ScaleToFit).StretchDirection(EStretchDirection::DownOnly)
                 [SNew(STextBlock).Text(Label).Font(Font(14)).ColorAndOpacity(FLinearColor::White)]];
}
// The Use key as the player bound it, named as the game's own prompts do; E if that lookup comes back empty.
FText UseKey(APlayerController *Player)
{
    const FText Key = Player ? UFGInputLibrary::GetInputActionNameAsText(Player, FName(TEXT("PlayerActions_Use"))) : FText();
    return Key.IsEmpty() ? FText::FromString(TEXT("E")) : Key;
}
} // namespace

UHyperpipesFlowWidget::UHyperpipesFlowWidget(const FObjectInitializer &ObjectInitializer) : Super(ObjectInitializer)
{
    mSupportsCaching = false;
    mSupportsStacking = false;
    SetIsFocusable(true);
    mUseKeyboard = true;
    mUseMouse = true;
    mCaptureInput = true;
    mDisablePlayerActions = true;
    mDisableBuildGunActions = true;
    mDisablePlayerEquipmentManagement = true;
    mFlushMouseKeysOnOpen = true;
    mDesiredHorizontalAlignment = HAlign_Fill;
    mDesiredVerticalAlignment = VAlign_Fill;
    mDesiredAlignmentSize = FSlateChildSize(ESlateSizeRule::Fill);
}

TSharedRef<SWidget> UHyperpipesFlowWidget::RebuildWidget()
{
    // Weak: the text below is read every frame, and someone else can dismantle the pipe or valve while the window is open.
    const TWeakObjectPtr<AFGBuildablePipeline> Pipe = Cast<AFGBuildablePipeline>(mInteractObject);
    const TWeakObjectPtr<AFGBuildablePipelinePump> Valve = Cast<AFGBuildablePipelinePump>(mInteractObject);
    const bool bValve = Valve.IsValid(), bOverflow = IsOverflow(Valve.Get());
    const auto PerMinute = [Pipe, Valve] {
        if (Valve.IsValid())
            return FMath::RoundToInt(ValveLimit(ValveRecord(Valve.Get())) * 60.f);
        return FMath::RoundToInt(Pipe.IsValid() ? CurrentPerMinute(Pipe.Get()) : TierPerMinute[0]);
    };
    const auto Percent = [Valve] { return FMath::RoundToInt(100.f * ValveThreshold(Valve.IsValid() ? ValveRecord(Valve.Get()) : nullptr)); };
    const FText Title = bOverflow ? NSLOCTEXT("Hyperpipes", "OverflowName", "Hyper Overflow Valve")
                        : bValve  ? NSLOCTEXT("Hyperpipes", "ValveName", "Hyper Valve")
                                  : NSLOCTEXT("Hyperpipes", "FluxName", "Hyperpipe Flux");
    const auto TitleBar = Surface(
        SNew(SHorizontalBox) + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(16, 0)[Text(Title, 18)] +
            SHorizontalBox::Slot().AutoWidth()[SNew(SBox).ToolTipText(NSLOCTEXT("Hyperpipes", "BoxClose", "Close")).WidthOverride(54).HeightOverride(42)[Action(FText::FromString(TEXT("×")), [this] { return Close(); })]],
        Hex(TEXT("3E3E3E")), FMargin(0));
    const auto Identity = Surface(
        SNew(SHorizontalBox) + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Text(NSLOCTEXT("Hyperpipes", "BoxNow", "Current limit"), 16)] +
            SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(STextBlock).Font(Font(14, true)).ColorAndOpacity(FicsitOrange).Text_Lambda([PerMinute, Percent, bOverflow] {
                const FText Rate = FText::Format(NSLOCTEXT("Hyperpipes", "BoxRate", "{0} M³ / MIN"), FText::AsNumber(PerMinute()));
                return bOverflow ? FText::Format(NSLOCTEXT("Hyperpipes", "BoxRateAt", "{0} · OPENS AT {1}%"), Rate, FText::AsNumber(Percent())) : Rate;
            })],
        PanelRaised, FMargin(16, 10));
    auto Presets = SNew(SHorizontalBox);
    const TArray<int32> PresetValues = bValve ? TArray<int32>{0, 600, 2400, 6000, 15000, 60000} : TArray<int32>{600, 2400, 6000, 15000, 30000, 60000};
    for (const int32 Preset : PresetValues)
        Presets->AddSlot().FillWidth(1).Padding(0, 0, Preset == 60000 ? 0 : 6, 0)[Action(FText::AsNumber(Preset), [this, Preset] {
            if (Field)
                Field->SetText(FText::FromString(FString::FromInt(Preset)));
            return FReply::Handled();
        })];
    const TSharedRef<SVerticalBox> Body = SNew(SVerticalBox) +
                      SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)[Text(NSLOCTEXT("Hyperpipes", "BoxLabel", "FLOW LIMIT (M³ PER MINUTE)"), 12, TextMuted, true)] +
                      SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)[SAssignNew(Field, SEditableTextBox)
                                                                                 .Style(&InputStyle())
                                                                                 .Text(FText::FromString(FString::FromInt(PerMinute())))
                                                                                 .SelectAllTextWhenFocused(true)
                                                                                 // The Use key, still held from opening the window, repeats into the field, and a letter makes the number unreadable.
                                                                                 .OnKeyCharHandler_Lambda([](const FGeometry &, const FCharacterEvent &Key) { return FChar::IsAlpha(Key.GetCharacter()) ? FReply::Handled() : FReply::Unhandled(); })
                                                                                 .OnTextCommitted_Lambda([this](const FText &, ETextCommit::Type Type) {
                                                                                     if (Type == ETextCommit::OnEnter)
                                                                                         Apply();
                                                                                 })] +
                      SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)[Presets];
    if (bOverflow)
        Body->AddSlot().AutoHeight().Padding(0, 0, 0, 6)[Text(NSLOCTEXT("Hyperpipes", "BoxThreshold", "OPENS WHEN WHAT FEEDS IT IS THIS FULL (%)"), 12, TextMuted, true)];
    if (bOverflow)
        Body->AddSlot().AutoHeight().Padding(0, 0, 0, 12)[SAssignNew(ThresholdField, SEditableTextBox)
                                                              .Style(&InputStyle())
                                                              .Text(FText::FromString(FString::FromInt(Percent())))
                                                              .SelectAllTextWhenFocused(true)
                                                              // The Use key, still held from opening the window, repeats into the field, and a letter makes the number unreadable.
                                                              .OnKeyCharHandler_Lambda([](const FGeometry &, const FCharacterEvent &Key) { return FChar::IsAlpha(Key.GetCharacter()) ? FReply::Handled() : FReply::Unhandled(); })
                                                              .OnTextCommitted_Lambda([this](const FText &, ETextCommit::Type Type) {
                                                                  if (Type == ETextCommit::OnEnter)
                                                                      Apply();
                                                              })];
    Body->AddSlot().AutoHeight()[Text(
        bOverflow ? NSLOCTEXT("Hyperpipes", "BoxHintOverflow",
                              "0 to 60,000, and 0 to 100%. Shut while the pipe or buffer feeding it is less full than that; open, it lets through up to "
                              "the limit. On a junction's side branch it takes only what the main line can't.")
        : bValve ? NSLOCTEXT("Hyperpipes", "BoxHintValve", "0 to 60,000; 0 closes the valve. Fluid passes one way only.")
                 : FText::Format(NSLOCTEXT("Hyperpipes", "BoxHint", "{0} to {1}. Sets every Flux pipe joined to this one; junctions and pumps end the run."),
                                 FText::AsNumber(int32(FluxMinPerMinute)), FText::AsNumber(int32(FluxMaxPerMinute))),
        12, TextMuted)];
    if (!bValve)
        Body->AddSlot().AutoHeight().HAlign(HAlign_Left).Padding(0, 12, 0, 0)[Action(NSLOCTEXT("Hyperpipes", "BoxDetails", "Pipe details"), [this] { return Details(); })];
    const auto Footer = Surface(
        SNew(SHorizontalBox) +
            SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 14, 0)[SNew(SBox).MinDesiredWidth(140)[Action(NSLOCTEXT("Hyperpipes", "BoxSet", "Set limit"), [this] { return Apply(); }, true)]] +
            SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Text(FText::Format(NSLOCTEXT("Hyperpipes", "BoxKeys", "Enter to set · {0} or Esc to close"), UseKey(GetOwningPlayer())), 12, TextMuted)] +
            SHorizontalBox::Slot().AutoWidth()[Action(NSLOCTEXT("Hyperpipes", "BoxCancel", "Cancel"), [this] { return Close(); })],
        PanelRaised, FMargin(14, 10));
    const auto Window = SNew(SVerticalBox) + SVerticalBox::Slot().AutoHeight()[TitleBar] +
                        SVerticalBox::Slot().AutoHeight()[Surface(SNew(SVerticalBox) + SVerticalBox::Slot().AutoHeight()[Identity] +
                                                                      SVerticalBox::Slot().AutoHeight().Padding(0, 8)[Surface(Body, PanelRaised, FMargin(20))] +
                                                                      SVerticalBox::Slot().AutoHeight()[Footer],
                                                                  Panel, FMargin(8))];
    SAssignNew(ContentRoot, SBox)[SNew(SOverlay) + SOverlay::Slot()[Surface(SNullWidget::NullWidget, FLinearColor(0, 0, 0, .38f), FMargin(0))] +
                                  SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(48)[SNew(SBox).WidthOverride(560)[Window]]];
    return ContentRoot.ToSharedRef();
}

void UHyperpipesFlowWidget::NativeConstruct()
{
    Super::NativeConstruct();
    SetAllNavigationRules(EUINavigationRule::Wrap, NAME_None); // Tab stays in the window
    if (Field)
        FSlateApplication::Get().SetKeyboardFocus(Field);
}

FReply UHyperpipesFlowWidget::Apply()
{
    // Empty: leave it as it is (-1).
    const auto Number = [](const TSharedPtr<SEditableTextBox> &Box) { return Box ? TypedNumber(Box->GetText().ToString()) : -1.f; };
    for (const TSharedPtr<SEditableTextBox> &Box : {Field, ThresholdField})
        if (Box && !Box->GetText().IsEmptyOrWhitespace() && Number(Box) < 0.f)
        {
            Box->SetError(NSLOCTEXT("Hyperpipes", "BoxNotANumber", "Type a number."));
            FSlateApplication::Get().SetKeyboardFocus(Box);
            return FReply::Handled();
        }
    const float PerMinute = Number(Field);
    auto *Player = Cast<AFGPlayerController>(GetOwningPlayer());
    auto *Remote = Player ? Player->GetRemoteCallObjectOfClass<UHyperpipesRemoteCallObject>() : nullptr;
    if (auto *Valve = Remote ? Cast<AFGBuildablePipelinePump>(mInteractObject) : nullptr)
        Remote->Server_SetValve(Valve, PerMinute >= 0.f ? PerMinute : FMath::RoundToFloat(ValveLimit(ValveRecord(Valve)) * 60.f), Number(ThresholdField));
    else if (auto *Pipe = Remote && PerMinute >= 0.f ? Cast<AFGBuildablePipeline>(mInteractObject) : nullptr)
        Remote->Server_SetLimit(Pipe, PerMinute);
    return Close();
}

// The game's own window for a pipe: its flow reading and flush buttons.
FReply UHyperpipesFlowWidget::Details()
{
    auto *Pipe = Cast<AFGBuildablePipeline>(mInteractObject);
    AFGHUD *HUD = GetOwningPlayer() ? Cast<AFGHUD>(GetOwningPlayer()->GetHUD()) : nullptr;
    const auto *Widget = FindFProperty<FSoftClassProperty>(AFGBuildable::StaticClass(), TEXT("mInteractWidgetSoftClass"));
    UClass *Window = Widget && IsValid(Pipe) ? Cast<UClass>(Widget->GetPropertyValue_InContainer(Pipe).LoadSynchronous()) : nullptr;
    if (!HUD || !Window)
        return FReply::Handled();
    Close();
    HUD->OpenInteractUI(Window, Pipe);
    return FReply::Handled();
}

FReply UHyperpipesFlowWidget::Close()
{
    if (bClosing)
        return FReply::Handled();
    bClosing = true;
    if (auto *Player = GetOwningPlayer())
        if (auto *HUD = Cast<AFGHUD>(Player->GetHUD()))
            if (auto *GameUI = HUD->GetGameUI())
                GameUI->PopWidget(this);
    SetVisibility(ESlateVisibility::Collapsed);
    if (ContentRoot)
        ContentRoot->SetContent(SNullWidget::NullWidget);
    RemoveFromParent();
    return FReply::Handled();
}

FReply UHyperpipesFlowWidget::NativeOnPreviewKeyDown(const FGeometry &Geometry, const FKeyEvent &Key)
{
    // Before the text field can swallow Escape or type the Use key; not on repeat, so the press that opened it doesn't shut it.
    const FKey Pressed = Key.GetKey();
    if (Pressed == EKeys::Escape)
        return Close();
    if (!Key.IsRepeat() && UFGInputLibrary::GetAbbreviatedKeyName(Pressed).EqualTo(UseKey(GetOwningPlayer())))
        return Close();
    if (Pressed == EKeys::Tab) // the game leaves it out of its menus too
        return FReply::Handled().SetNavigation(Key.IsShiftDown() ? EUINavigation::Previous : EUINavigation::Next, ENavigationGenesis::Keyboard);
    return Super::NativeOnPreviewKeyDown(Geometry, Key);
}

FReply UHyperpipesFlowWidget::NativeOnKeyDown(const FGeometry &Geometry, const FKeyEvent &Key)
{
    return Key.GetKey() == EKeys::Escape ? Close() : Super::NativeOnKeyDown(Geometry, Key);
}

void UHyperpipesFlowWidget::OnEscapePressed_Implementation() { Close(); }

void UHyperpipesFlowWidget::ReleaseSlateResources(bool bReleaseChildren)
{
    Super::ReleaseSlateResources(bReleaseChildren);
    ContentRoot.Reset();
    Field.Reset();
    ThresholdField.Reset();
}
