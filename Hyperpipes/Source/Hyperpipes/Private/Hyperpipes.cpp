#include "Hyperpipes.h"
#include "Buildables/FGBuildablePipeline.h"
#include "Buildables/FGBuildablePipelineAttachment.h"
#include "Buildables/FGBuildablePipelineJunction.h"
#include "Buildables/FGBuildablePipelinePump.h"
#include "Engine/Texture2D.h"
#include "FGBuildEffectActor.h"
#include "Materials/MaterialInstance.h"
#include "FGResearchTree.h"
#include "Modules/ModuleManager.h"
#include "Patching/NativeHookManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogHyperpipes, Log, All);
IMPLEMENT_MODULE(FDefaultGameModuleImpl, Hyperpipes)

namespace
{
constexpr int32 Tiers = 6;
// m³ a minute per tier (the game's limits are m³ a second, 10 on a vanilla Mk.2). research/feasibility.md: exact to
// 60,000 once each box holds limit/10 times its vanilla volume, with vanilla head lift.
constexpr float TierPerMinute[Tiers] = {1200.f, 2400.f, 6000.f, 15000.f, 30000.f, 60000.f};
// Junction and pump take the fastest tier's limit, so they never cap a run; the pipes set its pace.
constexpr float AttachmentPerMinute = 60000.f;
const TCHAR *const VanillaFactory = TEXT("/Game/FactoryGame/Buildable/Factory/");

// Every Hyperpipes buildable class, to its flow limit (m³/s).
TMap<const UClass *, float> Limits;
const float *LimitOf(const UObject *Buildable) { return Limits.Find(Buildable->GetClass()); }

// More flow needs bigger boxes: a box can't pass more in a tick than it holds (feasibility.md, level runs).
void Scale(FFluidBox &Box, float Limit, float Volume)
{
    Box.FlowLimit = Limit;
    Box.MaxContent *= Volume;
}
// Junctions and pumps get a fixed 100 m³ box (junction 10 x 10, pump 5 x 20), not the 100x their 60,000 limit would
// suggest: at 100x neither filled between Mk.1 pipes and passed less (feasibility.md, Sets 9, 10). A box passes about
// 1,000 m³/min per m³ at 30 Hz, so 100 m³ covers Mk.6 with room; the pump at 50 m³ capped Mk.6 at ~50,000.
float AttachmentVolume(const UObject *Attachment) { return Attachment->IsA<AFGBuildablePipelinePump>() ? 20.f : 10.f; }

// The pump puts its own limit (10) back on itself and its box every tick, so ours goes back on after (feasibility.md).
void KeepPumpLimit(AFGBuildablePipelinePump *Pump)
{
    const float *Limit = LimitOf(Pump);
    if (!Limit)
        return;
    static const FFloatProperty *Default = FindFProperty<FFloatProperty>(AFGBuildablePipelinePump::StaticClass(), TEXT("mDefaultFlowLimit"));
    if (Default)
        Default->SetPropertyValue_InContainer(Pump, *Limit);
    Pump->GetFluidBox()->FlowLimit = *Limit;
}

// The build gun's materialise effect looks for swap data on the material itself; ours are new instances of the game's
// pipe material, so each gets a copy of the nearest one up its parent chain (as Hyperbelt's materials do).
void GiveMaterialsBuildEffects()
{
    for (int32 Tier = 1; Tier <= Tiers; ++Tier)
    {
        const FString Path = FString::Printf(TEXT("/Hyperpipes/MI_HyperpipeMk%d.MI_HyperpipeMk%d"), Tier, Tier);
        UMaterialInterface *Material = LoadObject<UMaterialInterface>(nullptr, *Path);
        if (!Material || Material->GetAssetUserData<UFGBuildEffectMaterialSwapAssetData>())
            continue;
        UFGBuildEffectMaterialSwapAssetData *Swap = nullptr;
        for (UMaterialInterface *Up = Material; Up && !Swap; Up = Cast<UMaterialInstance>(Up) ? Cast<UMaterialInstance>(Up)->Parent.Get() : nullptr)
            Swap = Up->GetAssetUserData<UFGBuildEffectMaterialSwapAssetData>();
        if (!Swap)
        {
            UE_LOG(LogHyperpipes, Warning, TEXT("%s has no build effect to copy"), *Path);
            continue;
        }
        Material->AddToRoot();
        Material->AddAssetUserData(DuplicateObject(Swap, Material));
    }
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

UClass *Load(const FString &Asset) { return LoadClass<UObject>(nullptr, *FString::Printf(TEXT("/Hyperpipes/%s.%s_C"), *Asset, *Asset)); }

// Names, descriptions, limits, costs and unlocks onto the generated classes.
void SetUp()
{
    // ponytail: costs are a first pass, placed like Hyperbelt's; balance once the tiers are playable.
    const TArray<FItemAmount> Research[Tiers] = {
        Items({{TEXT("AluminumPlate"), 100}, {TEXT("Plastic"), 200}, {TEXT("Computer"), 25}}),
        Items({{TEXT("AluminumPlate"), 200}, {TEXT("AluminumCasing"), 100}, {TEXT("Computer"), 50}}),
        Items({{TEXT("ComputerSuper"), 50}, {TEXT("MotorLightweight"), 50}, {TEXT("ModularFrameFused"), 50}}),
        Items({{TEXT("FicsiteMesh"), 100}, {TEXT("TimeCrystal"), 50}, {TEXT("QuantumOscillator"), 25}}),
        Items({{TEXT("DarkMatter"), 100}, {TEXT("PressureConversionCube"), 25}, {TEXT("TemporalProcessor"), 25}}),
        Items({{TEXT("SingularityCell"), 50}, {TEXT("TemporalProcessor"), 50}, {TEXT("ModularFrameFused"), 100}}),
    };
    // Per pipe, which the build gun scales by length as for vanilla pipes.
    const TArray<FItemAmount> Build[Tiers] = {
        Items({{TEXT("AluminumPlate"), 1}, {TEXT("Plastic"), 1}}),
        Items({{TEXT("AluminumPlate"), 1}, {TEXT("Rubber"), 1}}),
        Items({{TEXT("AluminumPlate"), 1}, {TEXT("AluminumPlateReinforced"), 1}}),
        Items({{TEXT("FicsiteMesh"), 1}, {TEXT("TimeCrystal"), 1}}),
        Items({{TEXT("FicsiteMesh"), 1}, {TEXT("DarkMatter"), 1}}),
        Items({{TEXT("FicsiteMesh"), 1}, {TEXT("SingularityCell"), 1}}),
    };
    struct FPart
    {
        FString Asset;
        const TCHAR *VanillaDescriptor;
        FText Name, Description;
        float PerMinute;
        TArray<FItemAmount> Cost;
        int32 Research; // tier index whose research unlocks it
    };
    TArray<FPart> Parts;
    for (int32 Tier = 0; Tier < Tiers; ++Tier)
        Parts.Add({FString::Printf(TEXT("HyperpipeMk%d"), Tier + 1), TEXT("PipelineMk2/Desc_PipelineMK2"),
                   FText::Format(NSLOCTEXT("Hyperpipes", "PipeName", "Hyperpipe Mk.{0}"), Tier + 1),
                   FText::Format(NSLOCTEXT("Hyperpipes", "PipeInfo", "Carries up to {0} m³ of fluid per minute.\nUsed to transport fluids."),
                                 FText::AsNumber(FMath::RoundToInt(TierPerMinute[Tier]))),
                   TierPerMinute[Tier], Build[Tier], Tier});
    Parts.Add({TEXT("Hyperjunction"), TEXT("PipeJunction/Desc_PipelineJunction_Cross"), NSLOCTEXT("Hyperpipes", "JunctionName", "Hyperjunction"),
               NSLOCTEXT("Hyperpipes", "JunctionInfo", "Joins or splits Hyperpipes without slowing them down, up to 60,000 m³ per minute."),
               AttachmentPerMinute, Items({{TEXT("AluminumPlate"), 4}, {TEXT("Plastic"), 4}}), 0});
    Parts.Add({TEXT("Hyperpump"), TEXT("PipePumpMk2/Desc_PipelinePumpMK2"), NSLOCTEXT("Hyperpipes", "PumpName", "Hyperpump"),
               NSLOCTEXT("Hyperpipes", "PumpInfo", "Lifts fluid up to 50 m, as a Pipeline Pump Mk.2, at up to 60,000 m³ per minute."),
               AttachmentPerMinute, Items({{TEXT("AluminumPlate"), 4}, {TEXT("MotorLightweight"), 1}, {TEXT("Computer"), 1}}), 0});

    UHyperpipesUnlock *Unlocks[Tiers] = {};
    for (int32 Tier = 0; Tier < Tiers; ++Tier)
    {
        UClass *Schematic = Load(FString::Printf(TEXT("Research_HyperpipeMk%d"), Tier + 1));
        if (!Schematic)
        {
            UE_LOG(LogHyperpipes, Error, TEXT("Could not load Research_HyperpipeMk%d"), Tier + 1);
            continue;
        }
        Schematic->AddToRoot();
        Unlocks[Tier] = Cast<UHyperpipesUnlock>(UFGSchematic::GetUnlocks(Schematic)[0]);
        UClass *Icon = LoadClass<UFGItemDescriptor>(nullptr, *FString::Printf(TEXT("%sPipelineMk2/Desc_PipelineMK2.Desc_PipelineMK2_C"), VanillaFactory));
        Schematic->GetDefaultObject<UHyperpipesSchematic>()->Setup(
            Parts[Tier].Name,
            Tier == 0 ? FText::Format(NSLOCTEXT("Hyperpipes", "ResearchFirst", "Unlocks the {0} (up to {1} m³ per minute), the Hyperjunction and the Hyperpump."),
                                      Parts[Tier].Name, FText::AsNumber(FMath::RoundToInt(TierPerMinute[Tier])))
                      : FText::Format(NSLOCTEXT("Hyperpipes", "ResearchInfo", "Unlocks the {0}: up to {1} m³ of fluid per minute."), Parts[Tier].Name,
                                      FText::AsNumber(FMath::RoundToInt(TierPerMinute[Tier]))),
            Research[Tier], Icon ? UFGItemDescriptor::GetBigIcon(Icon) : nullptr);
    }
    for (int32 Order = 0; Order < Parts.Num(); ++Order)
    {
        const FPart &Part = Parts[Order];
        UClass *Buildable = Load(TEXT("Build_") + Part.Asset), *Descriptor = Load(TEXT("Desc_") + Part.Asset), *Recipe = Load(TEXT("Recipe_") + Part.Asset);
        const FString VanillaName = FPaths::GetCleanFilename(Part.VanillaDescriptor);
        UClass *VanillaDescriptor = LoadClass<UFGItemDescriptor>(nullptr, *FString::Printf(TEXT("%s%s.%s_C"), VanillaFactory, Part.VanillaDescriptor, *VanillaName));
        if (!Buildable || !Descriptor || !Recipe || !Unlocks[Part.Research])
        {
            UE_LOG(LogHyperpipes, Error, TEXT("Could not load %s; it will not be buildable"), *Part.Asset);
            continue;
        }
        // Keep them loaded: an unreferenced Blueprint class is collected between worlds and comes back vanilla.
        for (UClass *Class : {Buildable, Descriptor, Recipe})
            Class->AddToRoot();
        const float Limit = Part.PerMinute / 60.f;
        Limits.Add(Buildable, Limit);
        UObject *Defaults = Buildable->GetDefaultObject();
        if (auto *Pipe = Cast<AFGBuildablePipeline>(Defaults))
            Pipe->mFlowLimit = Limit;
        SetText(Defaults, TEXT("mDisplayName"), Part.Name);
        SetText(Defaults, TEXT("mDescription"), Part.Description);
        Descriptor->GetDefaultObject<UHyperpipesDescriptor>()->Setup(Buildable, VanillaDescriptor ? VanillaDescriptor->GetDefaultObject() : nullptr,
                                                                     Part.Name, Part.Description, Order + 1);
        Recipe->GetDefaultObject<UHyperpipesRecipe>()->Setup(Descriptor, Part.Cost);
        Unlocks[Part.Research]->Add(Recipe);
        UE_LOG(LogHyperpipes, Display, TEXT("%s: %.0f m³/min"), *Part.Name.ToString(), Part.PerMinute);
    }
}
} // namespace

void UHyperpipesDescriptor::Setup(UClass *Buildable, const UObject *VanillaDescriptor, const FText &Name, const FText &Description, int32 Order)
{
    mBuildableClass = Buildable;
    mUseDisplayNameAndDescription = true;
    mDisplayName = Name;
    mDescription = Description;
    if (!VanillaDescriptor)
        return;
    // The vanilla part's icons and build menu place, then into our own section just after its vanilla one.
    // ponytail: vanilla icons until the tiers get their own.
    for (const TCHAR *Property : {TEXT("mCategory"), TEXT("mSubCategories"), TEXT("mMenuPriority"), TEXT("mSmallIcon"), TEXT("mPersistentBigIcon")})
        CopyProperty(UFGItemDescriptor::StaticClass(), Property, VanillaDescriptor, this);
    mMenuPriority = Order;
    if (!mSubCategories.IsEmpty() && mSubCategories[0])
    {
        UHyperpipesSubCategory::Follow(mSubCategories[0]);
        mSubCategories = {UHyperpipesSubCategory::StaticClass()};
    }
}

UHyperpipesSubCategory::UHyperpipesSubCategory() { mDisplayName = NSLOCTEXT("Hyperpipes", "Section", "Hyperpipes"); }
void UHyperpipesSubCategory::Follow(TSubclassOf<UFGCategory> Vanilla)
{
    // The menu sorts sections by priority, lowest first; a hair above the vanilla section puts ours straight after it.
    // ponytail: assumes no vanilla section sits within 0.01 of another (as Hyperbelt).
    GetMutableDefault<UHyperpipesSubCategory>()->mMenuPriority = Vanilla.GetDefaultObject()->GetMenuPriorityFromInstance() + 0.01f;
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

void UHyperpipesGameInstanceModule::DispatchLifecycleEvent(ELifecyclePhase Phase)
{
    Super::DispatchLifecycleEvent(Phase);
    if (Phase != ELifecyclePhase::INITIALIZATION)
        return;
    SetUp();
#if !WITH_EDITOR
    GiveMaterialsBuildEffects();
    // Our classes only: vanilla pipes, junctions and pumps keep vanilla behaviour.
    SUBSCRIBE_METHOD_VIRTUAL_AFTER(AFGBuildablePipeline::BeginPlay, GetMutableDefault<AFGBuildablePipeline>(), [](AFGBuildablePipeline *Pipe) {
        if (const float *Limit = LimitOf(Pipe))
            Scale(*Pipe->GetFluidBox(), *Limit, FMath::Max(1.f, *Limit / FFluidBox::DEFAULT_FLOW_LIMIT));
    });
    // Junctions and pumps (the pump's BeginPlay calls this first, then KeepPumpLimit fixes its limit each tick).
    SUBSCRIBE_METHOD_VIRTUAL_AFTER(AFGBuildablePipelineAttachment::BeginPlay, GetMutableDefault<AFGBuildablePipelineJunction>(),
                                   [](AFGBuildablePipelineAttachment *Attachment) {
                                       if (const float *Limit = LimitOf(Attachment))
                                           Scale(*Attachment->GetFluidBox(), *Limit, AttachmentVolume(Attachment));
                                   });
    SUBSCRIBE_METHOD_VIRTUAL_AFTER(AFGBuildablePipelinePump::Factory_Tick, GetMutableDefault<AFGBuildablePipelinePump>(),
                                   [](AFGBuildablePipelinePump *Pump, float) { KeepPumpLimit(Pump); });
#endif
}

void UHyperpipesWorldModule::DispatchLifecycleEvent(ELifecyclePhase Phase)
{
    if (Phase == ELifecyclePhase::CONSTRUCTION)
    {
        // Before SML registers this module's content: the MAM tree and its researches.
        if (UClass *Tree = Load(TEXT("ResearchTree_Hyperpipes")))
        {
            mResearchTrees.AddUnique(Tree);
            if (UClass *Icon = LoadClass<UFGItemDescriptor>(nullptr, *FString::Printf(TEXT("%sPipelineMk2/Desc_PipelineMK2.Desc_PipelineMK2_C"), VanillaFactory)))
                if (auto *Brush = FindFProperty<FStructProperty>(UFGResearchTree::StaticClass(), TEXT("mResearchTreeIcon")))
                {
                    FSlateBrush *Value = Brush->ContainerPtrToValuePtr<FSlateBrush>(Tree->GetDefaultObject());
                    Value->SetResourceObject(UFGItemDescriptor::GetBigIcon(Icon));
                    Value->ImageSize = FVector2D(256.f, 256.f);
                }
        }
        else
            UE_LOG(LogHyperpipes, Error, TEXT("Could not load the Hyperpipes research tree; nothing can be unlocked"));
        for (int32 Tier = 1; Tier <= Tiers; ++Tier)
            if (UClass *Schematic = Load(FString::Printf(TEXT("Research_HyperpipeMk%d"), Tier)))
                mSchematics.AddUnique(Schematic);
    }
    Super::DispatchLifecycleEvent(Phase);
}
