#include "PipeFlowTestActors.h"

#include "Buildables/FGBuildablePipeline.h"
#include "Buildables/FGBuildablePipelinePump.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FGPipeConnectionComponent.h"
#include "FGBuildableSubsystem.h"
#include "FGPipeSubsystem.h"
#include "Resources/FGItemDescriptor.h"
#include "Components/SplineComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogPipeFlowTest, Display, All);

TMap<TWeakObjectPtr<AFGBuildablePipelinePump>, float> GPumpLimits;
int64 GPumpHookCalls = 0;

static FFloatProperty *PumpFloat(const TCHAR *Name)
{
    return FindFProperty<FFloatProperty>(AFGBuildablePipelinePump::StaticClass(), Name);
}

void ReapplyPumpLimit(AFGBuildablePipelinePump *Pump)
{
    const float *Limit = GPumpLimits.Find(Pump);
    if (!Limit)
        return;
    ++GPumpHookCalls;
    static FFloatProperty *Default = PumpFloat(TEXT("mDefaultFlowLimit"));
    if (Default)
        Default->SetPropertyValue_InContainer(Pump, *Limit);
    Pump->GetFluidBox()->FlowLimit = *Limit;
}

namespace
{
// The game's test helpers (FGTestBlueprintFunctionLibrary) are stubbed out in shipping servers,
// so spawn through the buildable subsystem, as holograms do.
AFGBuildable *SpawnBuildable(UWorld *World, UClass *Class, const FTransform &T, TFunctionRef<void(AFGBuildable *)> Before)
{
    AFGBuildableSubsystem *Buildables = AFGBuildableSubsystem::Get(World);
    AFGBuildable *B = Buildables ? Buildables->BeginSpawnBuildable(Class, T) : nullptr;
    if (B)
    {
        Before(B);
        B->FinishSpawning(T);
    }
    return B;
}

UFGPipeConnectionComponent *Facing(AActor *Actor, const FVector &Dir)
{
    UFGPipeConnectionComponent *Best = nullptr;
    float BestDot = -2.f;
    if (IFGFluidIntegrantInterface *I = Cast<IFGFluidIntegrantInterface>(Actor))
        for (UFGPipeConnectionComponent *C : I->GetPipeConnections())
            if (C && FVector::DotProduct(C->GetForwardVector(), Dir) > BestDot)
                BestDot = FVector::DotProduct(C->GetForwardVector(), Dir), Best = C;
    return Best;
}

void Connect(UFGPipeConnectionComponent *A, UFGPipeConnectionComponent *B)
{
    if (A && B && A->GetConnection() != B)
        A->SetConnection(B);
}

FString BoxText(FFluidBox *B)
{
    return B ? FString::Printf(TEXT("content %.2f/%.2f limit %.1f through %.2f Z %.1f [%.1f..%.1f] h %.2f"), B->Content, B->MaxContent,
                               B->FlowLimit, B->FlowThrough, B->Z, B->LowZ, B->HighZ, B->Height)
             : TEXT("no box");
}
} // namespace

APipeFlowTestEnd::APipeFlowTestEnd()
{
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    Pipe = CreateDefaultSubobject<UFGPipeConnectionComponent>(TEXT("Pipe"));
    Pipe->SetupAttachment(RootComponent);
    Pipe->SetPipeConnectionType(EPipeConnectionType::PCT_ANY);
    // Big enough that one tick never drains or fills it, even at 1,000 m³/s.
    Box.MaxContent = 500.f;
    Box.FlowLimit = 100000.f;
}

void APipeFlowTestEnd::BeginPlay()
{
    Super::BeginPlay();
    Pipe->SetFluidIntegrant(this);
    if (AFGPipeSubsystem *Pipes = AFGPipeSubsystem::Get(GetWorld()))
        Pipes->RegisterFluidIntegrant(this);
}

void APipeFlowTestEnd::EndPlay(const EEndPlayReason::Type Reason)
{
    if (AFGPipeSubsystem *Pipes = AFGPipeSubsystem::Get(GetWorld()))
        Pipes->UnregisterFluidIntegrant(this);
    Super::EndPlay(Reason);
}

void APipeFlowTestEnd::Step(float Dt)
{
    if (bSource)
    {
        const float Full = Box.MaxContent * (1.f + Box.MaxOverfillPct);
        const float Add = Feed > 0 ? FMath::Min(Full - Box.Content, Feed * Dt) : Full - Box.Content;
        Moved += Add;
        Box.Content += Add;
    }
    else
    {
        Moved += Box.Content;
        Box.Content = 0.f;
    }
}

APipeFlowTestManager::APipeFlowTestManager()
{
    PrimaryActorTick.bCanEverTick = true;
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void APipeFlowTestManager::Tick(float Dt)
{
    Super::Tick(Dt);
    Clock += Dt;
    if (!bBuilt)
    {
        if (Clock - Dt <= 0)
            UE_LOG(LogPipeFlowTest, Display, TEXT("Manager ticking at %s"), *GetActorLocation().ToString());
        // Let the save finish loading first.
        if (Clock > 20.0)
            Build(), BuiltAt = Clock;
        return;
    }
    for (FRig &Rig : Rigs)
    {
        if (!Rig.bOk)
            continue;
        if (Rig.Middle != EMiddle::None)
        {
            Rig.PreBoxLimit = Cast<IFGFluidIntegrantInterface>(Rig.Parts.Last())->GetFluidBox()->FlowLimit;
            if (AFGBuildablePipelinePump *Pump = Cast<AFGBuildablePipelinePump>(Rig.Parts.Last()))
                Rig.PreDefault = Pump->GetDefaultFlowLimit();
        }
        Apply(Rig);
        Rig.Source->Step(Dt);
        Rig.Sink->Step(Dt);
        if (Rig.Feed > 0)
        {
            const double Since = Clock - BuiltAt;
            if (Rig.FirstOut < 0 && Rig.Sink->Moved > 0)
                Rig.FirstOut = Since;
            Rig.FillBucket += Rig.Sink->Moved, Rig.FillTime += Dt;
            if (Rig.FillTime >= 1.0)
            {
                if (Rig.Steady < 0 && Rig.FillBucket / Rig.FillTime >= 0.95 * Rig.Feed)
                    Rig.Steady = Since;
                Rig.FillBucket = Rig.FillTime = 0;
            }
        }
    }
    if (!bWarm && Clock > 60.0)
    {
        // Settled: count from here.
        bWarm = true;
        for (FRig &Rig : Rigs)
            if (Rig.bOk)
                Rig.Source->Moved = Rig.Sink->Moved = 0;
        Window = 0, Ticks = 0;
        UE_LOG(LogPipeFlowTest, Display, TEXT("Warm-up over, measuring"));
        return;
    }
    if (!bWarm)
        return;
    Window += Dt;
    ++Ticks;
    for (FRig &Rig : Rigs)
    {
        if (!Rig.bOk)
            continue;
        Rig.Bucket += Rig.Sink->Moved;
        Rig.Sunk += Rig.Sink->Moved;
        Rig.Sourced += Rig.Source->Moved;
        Rig.Source->Moved = Rig.Sink->Moved = 0;
        Rig.BucketTime += Dt;
        if (Rig.BucketTime >= 1.0)
        {
            const double PerMin = Rig.Bucket / Rig.BucketTime * 60.0;
            Rig.Min = FMath::Min(Rig.Min, PerMin), Rig.Max = FMath::Max(Rig.Max, PerMin);
            Rig.Bucket = Rig.BucketTime = 0;
        }
    }
    if (Window >= 30.0)
        Report();
}

void APipeFlowTestManager::Report()
{
    UE_LOG(LogPipeFlowTest, Display, TEXT("--- %.0f s window, %.1f ticks/s ---"), Window, Ticks / Window);
    for (FRig &Rig : Rigs)
    {
        if (!Rig.bOk)
            continue;
        FFluidBox *A = Cast<IFGFluidIntegrantInterface>(Rig.Parts[0])->GetFluidBox();
        FString Extra = TEXT(" | fill");
        for (AActor *Part : Rig.Parts)
            if (Cast<AFGBuildablePipeline>(Part))
            {
                FFluidBox *P = Cast<IFGFluidIntegrantInterface>(Part)->GetFluidBox();
                Extra += FString::Printf(TEXT(" %.0f%%"), P->Content / P->MaxContent * 100.f);
            }
        if (Rig.Middle != EMiddle::None)
        {
            FFluidBox *M = Cast<IFGFluidIntegrantInterface>(Rig.Parts.Last())->GetFluidBox();
            AFGBuildableFactory *F = Cast<AFGBuildableFactory>(Rig.Parts.Last());
            Extra += FString::Printf(TEXT(" | middle %s added %.1f x%.0f power %d"), *BoxText(M), M->AddedPressure, M->AddedPressureToggle, F && F->HasPower());
            if (AFGBuildablePipelinePump *Pump = Cast<AFGBuildablePipelinePump>(F))
                Extra += FString::Printf(TEXT(" pump limit %.1f default %.1f user %.1f; before override: box %.1f default %.1f"), Pump->GetFlowLimit(),
                                         Pump->GetDefaultFlowLimit(), Pump->GetUserFlowLimit(), Rig.PreBoxLimit, Rig.PreDefault);
        }
        if (&Rig == &Rigs[0])
            UE_LOG(LogPipeFlowTest, Display, TEXT("Pump hook calls so far: %lld"), GPumpHookCalls);
        if (Rig.Feed > 0)
            Extra += FString::Printf(TEXT(" | fed %.0f/min: first out %.0f s, 95%% by %.0f s (-1: not yet)"), Rig.Feed * 60.f, Rig.FirstOut, Rig.Steady);
        UE_LOG(LogPipeFlowTest, Display, TEXT("%-34s limit %6.0f/min: drained %8.0f/min, fed %8.0f/min, per-second %8.0f..%8.0f | pipe A %s%s"),
               *Rig.Name, Rig.Limit * 60.f, Rig.Sunk / Window * 60.0, Rig.Sourced / Window * 60.0, Rig.Min, Rig.Max, *BoxText(A), *Extra);
        Rig.Sunk = Rig.Sourced = 0, Rig.Min = 1e30, Rig.Max = 0;
    }
    Window = 0, Ticks = 0;
}

void APipeFlowTestManager::Apply(FRig &Rig)
{
    if (Rig.HyperTier)
        return; // the mod sets its own limits and volumes
    for (int32 i = 0; i < Rig.Parts.Num(); ++i)
    {
        const bool bMiddle = Rig.Middle != EMiddle::None && i == Rig.Parts.Num() - 1;
        const float Limit = bMiddle && !Rig.bMiddleLimit ? FFluidBox::DEFAULT_FLOW_LIMIT : Rig.Limit;
        if (AFGBuildablePipeline *P = Cast<AFGBuildablePipeline>(Rig.Parts[i]))
            P->mFlowLimit = Limit;
        if (AFGBuildablePipelinePump *Pump = Cast<AFGBuildablePipelinePump>(Rig.Parts[i]))
        {
            if (Rig.bPumpHook && Limit != FFluidBox::DEFAULT_FLOW_LIMIT)
                GPumpLimits.Add(Pump, Limit);
            // Private UPROPERTYs: the pump copies these onto its box itself.
            static FFloatProperty *Default = FindFProperty<FFloatProperty>(AFGBuildablePipelinePump::StaticClass(), TEXT("mDefaultFlowLimit"));
            static FFloatProperty *User = FindFProperty<FFloatProperty>(AFGBuildablePipelinePump::StaticClass(), TEXT("mUserFlowLimit"));
            static bool bLogged = false;
            if (!bLogged)
            {
                bLogged = true;
                UE_LOG(LogPipeFlowTest, Display, TEXT("Pump properties: default %d, user %d"), !!Default, !!User);
            }
            if (Default)
                Default->SetPropertyValue_InContainer(Pump, Limit);
            if (User)
                User->SetPropertyValue_InContainer(Pump, -1.f);
        }
        FFluidBox *B = Cast<IFGFluidIntegrantInterface>(Rig.Parts[i])->GetFluidBox();
        B->FlowLimit = Limit;
        if (Rig.bScaleVolume)
        {
            const float Scale = Limit / FFluidBox::DEFAULT_FLOW_LIMIT;
            B->MaxContent = Rig.BaseMaxContent[i] * Scale;
            if (Rig.Overfill > 0 && (!Rig.bOverfillPipesOnly || Cast<AFGBuildablePipeline>(Rig.Parts[i])))
                B->MaxOverfillPct = FMath::Min(1.f, Rig.BaseOverfill[i] * Rig.Overfill / Scale);
        }
    }
}

void APipeFlowTestManager::Build()
{
    bBuilt = true;
    // -PipeFlowSet=1: flow limits on level pipes (first test). 2 (default): height and pumps.
    int32 Set = 2;
    FParse::Value(FCommandLine::Get(), TEXT("PipeFlowSet="), Set);
    auto Add = [this](float Limit, EMiddle Middle, bool bMiddleLimit, bool bScale, float Rise = 0, float Head = 0, float Yaw = 0) {
        FRig &Rig = Rigs.AddDefaulted_GetRef();
        Rig.Limit = Limit, Rig.Middle = Middle, Rig.bMiddleLimit = bMiddleLimit, Rig.bScaleVolume = bScale, Rig.Rise = Rise,
        Rig.SourceHead = Head, Rig.PumpYaw = Yaw;
        Rig.Name = FString::Printf(TEXT("%s%s%s rise %+.0f head %.0f%s"),
                                   Middle == EMiddle::None ? TEXT("pipe") : Middle == EMiddle::Junction ? TEXT("junction") : TEXT("pump"),
                                   bScale ? TEXT("+vol") : TEXT(""), bMiddleLimit ? TEXT("") : TEXT(" (vanilla)"), Rise, Head,
                                   Yaw ? TEXT(" reversed") : TEXT(""));
    };
    if (Set == 1)
    {
        Add(10, EMiddle::Junction, true, false);
        for (float L : {20.f, 50.f, 100.f, 200.f, 500.f, 1000.f})
            Add(L, EMiddle::Junction, true, false);
        for (float L : {20.f, 50.f, 100.f, 200.f, 500.f, 1000.f})
            Add(L, EMiddle::Junction, true, true);
        Add(100, EMiddle::None, true, false);
        Add(100, EMiddle::Junction, false, false);
    }
    else if (Set == 3)
    {
        // Pump limit put back right after the pump's own tick (as a Hyperpump subclass would).
        auto Hooked = [&](float Limit, bool bScale, float Rise) {
            Add(Limit, EMiddle::Pump, true, bScale, Rise);
            Rigs.Last().bPumpHook = true;
            Rigs.Last().Name += TEXT(" hooked");
        };
        Add(100, EMiddle::Pump, false, false, 0); // control: vanilla pump
        Hooked(100, false, 0);
        Hooked(100, false, 40);
        Hooked(1000, true, 0);
        Hooked(1000, true, 40);
        Hooked(1000, true, 70); // beyond the Mk.2's head
    }
    else if (Set == 4)
    {
        // Head lift ceiling: does scaling the volume let a pump lift further than its rated head?
        auto Hooked = [&](float Limit, bool bScale, float Rise) {
            Add(Limit, EMiddle::Pump, true, bScale, Rise);
            Rigs.Last().bPumpHook = true;
            Rigs.Last().Name += TEXT(" hooked");
        };
        Add(10, EMiddle::Pump, true, false, 50);
        Add(10, EMiddle::Pump, true, false, 70);
        Hooked(100, false, 70);
        Hooked(100, true, 70);
        for (float Rise : {100.f, 150.f, 300.f})
            Hooked(1000, true, Rise);
        // No pump: does a scaled run climb on its own?
        Add(1000, EMiddle::Junction, true, true, 10);
        Add(1000, EMiddle::Junction, true, true, 40);
    }
    else if (Set == 5)
    {
        // Scaled volume with the overfill kept at its vanilla m³: does head lift come back?
        auto Rig = [&](float Limit, EMiddle Middle, float Rise, bool bKeep) {
            Add(Limit, Middle, true, true, Rise);
            Rigs.Last().Overfill = bKeep ? 1.f : 0.f;
            Rigs.Last().bPumpHook = Middle == EMiddle::Pump;
            Rigs.Last().Name += bKeep ? TEXT(" keep-overfill") : TEXT("");
        };
        for (bool bKeep : {false, true})
        {
            Rig(1000, EMiddle::Junction, 0, bKeep);
            Rig(1000, EMiddle::Junction, 10, bKeep);
            Rig(1000, EMiddle::Pump, 40, bKeep);
            Rig(1000, EMiddle::Pump, 100, bKeep);
        }
        Rig(100, EMiddle::Junction, 10, true);
        Rig(100, EMiddle::Pump, 40, true);
    }
    else if (Set == 6)
    {
        // Climbs cut into 4 pieces. Vanilla control, then 60,000/min scaled with the overfill held at 1x / 10x vanilla m³.
        auto Rig = [&](float Limit, EMiddle Middle, float Rise, float Overfill, bool bPipesOnly) {
            Add(Limit, Middle, true, Limit != 10.f, Rise);
            FRig &R = Rigs.Last();
            R.Segments = 4, R.Overfill = Overfill, R.bOverfillPipesOnly = bPipesOnly, R.bPumpHook = Middle == EMiddle::Pump;
            if (Overfill > 0)
                R.Name += FString::Printf(TEXT(" ovf%.0f%s"), Overfill, bPipesOnly ? TEXT(" pipes") : TEXT(""));
        };
        for (auto [Limit, Overfill, bPipesOnly] : {TTuple<float, float, bool>{10, 0, false}, {1000, 1, false}, {1000, 1, true}, {1000, 10, false}})
        {
            Rig(Limit, EMiddle::Junction, 10, Overfill, bPipesOnly);
            Rig(Limit, EMiddle::Pump, 40, Overfill, bPipesOnly);
            Rig(Limit, EMiddle::Pump, 70, Overfill, bPipesOnly);
        }
    }
    else if (Set == 7)
    {
        // Ceilings in 4-piece climbs: vanilla vs 60,000/min scaled (overfill % unchanged).
        for (float Limit : {10.f, 1000.f})
        {
            for (float Rise : {10.f, 20.f, 40.f})
                Add(Limit, EMiddle::Junction, true, Limit != 10.f, Rise);
            for (float Rise : {70.f, 100.f, 150.f})
            {
                Add(Limit, EMiddle::Pump, true, Limit != 10.f, Rise);
                Rigs.Last().bPumpHook = true;
            }
        }
        for (FRig &R : Rigs)
            R.Segments = 4;
    }
    else if (Set == 8)
    {
        // The Hyperpipes mod's own classes, as built: no limits or volumes set by this test.
        constexpr float PerMinute[] = {1200, 2400, 6000, 15000, 30000, 60000};
        auto Hyper = [&](int32 Tier, EMiddle Middle, float Rise) {
            Add(PerMinute[Tier - 1] / 60.f, Middle, true, false, Rise);
            FRig &R = Rigs.Last();
            R.HyperTier = Tier, R.Segments = 4;
            R.Name = FString::Printf(TEXT("Hyperpipe Mk.%d %s rise %+.0f"), Tier, Middle == EMiddle::Pump ? TEXT("pump") : TEXT("junction"), Rise);
        };
        for (int32 Tier = 1; Tier <= 6; ++Tier)
            Hyper(Tier, EMiddle::Junction, 0);
        Hyper(6, EMiddle::Junction, 20);
        Hyper(6, EMiddle::Pump, 0);
        Hyper(6, EMiddle::Pump, 40);
        Hyper(6, EMiddle::Pump, 100);
        Hyper(1, EMiddle::Pump, 40);
        Hyper(1, EMiddle::Pump, 0);
        Hyper(2, EMiddle::Pump, 0);
    }
    else if (Set == 9)
    {
        // Mk.1 / Mk.2 shortfall: does the Hyperjunction's 100x volume hold them back?
        constexpr float PerMinute[] = {1200, 2400, 6000, 15000, 30000, 60000};
        auto Hyper = [&](int32 Tier, EMiddle Middle, float Volume) {
            Add(PerMinute[Tier - 1] / 60.f, Middle, true, false, 0);
            FRig &R = Rigs.Last();
            R.HyperTier = Tier, R.Segments = 4, R.MiddleVolume = Volume;
            R.Name = FString::Printf(TEXT("Mk.%d %s volume x%.0f"), Tier, Middle == EMiddle::None ? TEXT("no middle") : TEXT("junction"), Volume ? Volume : 100.f);
        };
        for (float Volume : {0.f, 20.f, 4.f, 2.f, 1.f})
            Hyper(1, EMiddle::Junction, Volume);
        for (float Volume : {0.f, 4.f})
            Hyper(2, EMiddle::Junction, Volume);
        Hyper(1, EMiddle::None, 0);
        Hyper(6, EMiddle::Junction, 10);
    }
    else if (Set == 11)
    {
        // The Flux (Mk7): its Mk.1 default, then runs set through the mod's SetRunLimit, as the flow window does.
        auto Flux = [&](float PerMinute, EMiddle Middle, float Rise) {
            Add((PerMinute ? PerMinute : 1200.f) / 60.f, Middle, true, false, Rise);
            FRig &R = Rigs.Last();
            R.HyperTier = 7, R.Segments = 4, R.FluxPerMinute = PerMinute;
            R.Name = FString::Printf(TEXT("Flux %s %s rise %+.0f"), PerMinute ? *FString::Printf(TEXT("set %.0f"), PerMinute) : TEXT("default"),
                                     Middle == EMiddle::Pump ? TEXT("pump") : Middle == EMiddle::None ? TEXT("no middle") : TEXT("junction"), Rise);
        };
        Flux(0, EMiddle::Junction, 0);
        Flux(60000, EMiddle::Junction, 0);
        Flux(15000, EMiddle::None, 0);
        Flux(600, EMiddle::Junction, 0);
        Flux(60000, EMiddle::Pump, 40);
    }
    else if (Set == 12)
    {
        // Fed at 600 m³/min, a machine's rate, as in game: how long until fluid comes out, and until it all does.
        constexpr float PerMinute[] = {1200, 2400, 6000, 15000, 30000, 60000};
        auto Fed = [&](int32 Tier, EMiddle Middle, float Rise) {
            Add(PerMinute[Tier - 1] / 60.f, Middle, true, false, Rise);
            FRig &R = Rigs.Last();
            R.HyperTier = Tier, R.Segments = 4, R.Feed = 10.f;
            R.Name = FString::Printf(TEXT("Fed Mk.%d %s rise %+.0f"), Tier, Middle == EMiddle::Pump ? TEXT("pump") : TEXT("junction"), Rise);
        };
        for (int32 Tier : {1, 3, 6})
            Fed(Tier, EMiddle::Junction, 0);
        for (int32 Tier : {1, 6})
            Fed(Tier, EMiddle::Pump, 20);
    }
    else if (Set == 10)
    {
        // Hyperpump volume: x10 (the mod now), x20, x40, x100, at Mk.1 and Mk.6, level and up 40 m.
        constexpr float PerMinute[] = {1200, 2400, 6000, 15000, 30000, 60000};
        for (float Volume : {20.f, 40.f, 100.f})
            for (int32 Tier : {1, 6})
                for (float Rise : {0.f, 40.f})
                {
                    Add(PerMinute[Tier - 1] / 60.f, EMiddle::Pump, true, false, Rise);
                    FRig &R = Rigs.Last();
                    R.HyperTier = Tier, R.Segments = 4, R.MiddleVolume = Volume;
                    R.Name = FString::Printf(TEXT("Mk.%d pump x%.0f rise %+.0f"), Tier, Volume, Rise);
                }
    }
    else
    {
        // Climbing on the source's own head (a machine port's), no pump.
        for (float L : {10.f, 1000.f})
            for (float Rise : {5.f, 20.f})
                Add(L, EMiddle::Junction, true, true, Rise, 10);
        // Downhill: does gravity push past the limit?
        for (float L : {10.f, 1000.f})
            Add(L, EMiddle::Junction, true, true, -20);
        // Control: 40 m up with no head and no pump.
        Add(10, EMiddle::Junction, true, true, 40);
        // Mk.2 pump (50 m head) lifting 40 m.
        Add(10, EMiddle::Pump, true, true, 40);
        Add(10, EMiddle::Pump, true, true, 40, 0, 180);
        Add(100, EMiddle::Pump, false, true, 40);
        Add(100, EMiddle::Pump, true, true, 40);
        Add(1000, EMiddle::Pump, true, true, 40);
        Add(1000, EMiddle::Pump, true, true, 0);
        // Beyond its head: 70 m.
        Add(1000, EMiddle::Pump, true, true, 70);
    }
    for (int32 i = 0; i < Rigs.Num(); ++i)
        Rigs[i].bOk = BuildRig(Rigs[i], GetActorLocation() + FVector(0, i * 3000.0, 0));
    // Flux rigs: each run set by calling the mod's SetRunLimit by name on one of its pipes (the first, and the last, so
    // both sides of a junction or pump). The rest of each run has to follow.
    UClass *Store = FindObject<UClass>(nullptr, TEXT("/Script/Hyperpipes.HyperpipesSubsystem"));
    AActor *Subsystem = nullptr;
    for (TActorIterator<AActor> It(GetWorld(), Store); Store && It && !Subsystem; ++It)
        Subsystem = *It;
    UFunction *SetRunLimit = Subsystem ? Subsystem->FindFunction(TEXT("SetRunLimit")) : nullptr;
    for (FRig &Rig : Rigs)
        if (Rig.bOk && Rig.FluxPerMinute > 0)
        {
            if (!SetRunLimit)
            {
                UE_LOG(LogPipeFlowTest, Error, TEXT("%s: no Hyperpipes SetRunLimit to call"), *Rig.Name);
                continue;
            }
            const int32 LastPipe = Rig.Parts.Num() - (Rig.Middle == EMiddle::None ? 1 : 2);
            for (int32 i : {0, LastPipe})
            {
                struct { AFGBuildablePipeline *Pipe; float PerMinute; } Args{Cast<AFGBuildablePipeline>(Rig.Parts[i]), Rig.FluxPerMinute};
                Subsystem->ProcessEvent(SetRunLimit, &Args);
            }
            for (AActor *Part : Rig.Parts)
                if (auto *Pipe = Cast<AFGBuildablePipeline>(Part))
                    UE_LOG(LogPipeFlowTest, Display, TEXT("%s: %s limit %.0f/min, holds %.1f m3"), *Rig.Name, *Pipe->GetName(),
                           Pipe->GetFluidBox()->FlowLimit * 60.f, Pipe->GetFluidBox()->MaxContent);
        }
}

bool APipeFlowTestManager::BuildRig(FRig &Rig, const FVector &Origin)
{
    UWorld *World = GetWorld();
    AFGPipeSubsystem *Pipes = AFGPipeSubsystem::Get(World);
    UClass *PipeClass = LoadClass<AFGBuildable>(nullptr, TEXT("/Game/FactoryGame/Buildable/Factory/PipelineMk2/Build_PipelineMK2.Build_PipelineMK2_C"));
    UClass *JunctionClass = LoadClass<AFGBuildable>(nullptr, TEXT("/Game/FactoryGame/Buildable/Factory/PipeJunction/Build_PipelineJunction_Cross.Build_PipelineJunction_Cross_C"));
    UClass *PumpClass = LoadClass<AFGBuildable>(nullptr, TEXT("/Game/FactoryGame/Buildable/Factory/PipePumpMk2/Build_PipelinePumpMK2.Build_PipelinePumpMK2_C"));
    static UClass *Water = LoadClass<UFGItemDescriptor>(nullptr, TEXT("/Game/FactoryGame/Resource/RawResources/Water/Desc_Water.Desc_Water_C"));
    if (Rig.HyperTier)
    {
        auto Hyper = [](const FString &Name) { return LoadClass<AFGBuildable>(nullptr, *FString::Printf(TEXT("/Hyperpipes/%s.%s_C"), *Name, *Name)); };
        PipeClass = Hyper(FString::Printf(TEXT("Build_HyperpipeMk%d"), Rig.HyperTier));
        JunctionClass = Hyper(TEXT("Build_Hyperjunction"));
        PumpClass = Hyper(TEXT("Build_Hyperpump"));
    }
    if (!Pipes || !PipeClass || !JunctionClass || !PumpClass || !Water)
    {
        UE_LOG(LogPipeFlowTest, Error, TEXT("Missing: subsystem %d pipe %d junction %d water %d"), !!Pipes, !!PipeClass, !!JunctionClass, !!Water);
        return false;
    }
    const double Span = Rig.Middle != EMiddle::None ? 6000.0 : 5000.0; // cm, source to drain
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    Rig.Source = World->SpawnActor<APipeFlowTestEnd>(Origin, FRotator::ZeroRotator, Params);
    Rig.Sink = World->SpawnActor<APipeFlowTestEnd>(Origin + FVector(Span, 0, Rig.Rise * 100.0), FRotator(0, 180, 0), Params);
    Rig.Source->bSource = true;
    Rig.Source->Feed = Rig.Feed;

    TArray<TPair<UFGPipeConnectionComponent *, UFGPipeConnectionComponent *>> Runs;
    if (Rig.Middle != EMiddle::None)
    {
        AActor *Junction = SpawnBuildable(World, Rig.Middle == EMiddle::Pump ? PumpClass : JunctionClass,
                                          FTransform(FRotator(0, Rig.PumpYaw, 0), Origin + FVector(Span / 2, 0, 0)), [](AFGBuildable *) {});
        if (!Junction)
        {
            UE_LOG(LogPipeFlowTest, Error, TEXT("%s: no junction"), *Rig.Name);
            return false;
        }
        for (UFGPipeConnectionComponent *C : Cast<IFGFluidIntegrantInterface>(Junction)->GetPipeConnections())
            if (Rig.bAnyPorts)
                C->SetPipeConnectionType(EPipeConnectionType::PCT_ANY);
        for (UFGPipeConnectionComponent *C : Cast<IFGFluidIntegrantInterface>(Junction)->GetPipeConnections())
            UE_LOG(LogPipeFlowTest, Display, TEXT("%s: %s port %s faces %s, type %d"), *Rig.Name, *Junction->GetClass()->GetName(), *C->GetName(),
                   *C->GetForwardVector().ToCompactString(), (int32)C->GetPipeConnectionType());
        Rig.Parts.Add(Junction); // moved to the end below
        Runs.Add({Rig.Source->Pipe, Facing(Junction, FVector(-1, 0, 0))});
        Runs.Add({Facing(Junction, FVector(1, 0, 0)), Rig.Sink->Pipe});
    }
    else
        Runs.Add({Rig.Source->Pipe, Rig.Sink->Pipe});

    TArray<AActor *> Pipelines;
    for (auto &[RunFrom, RunTo] : Runs)
    for (int32 Seg = 0; Seg < Rig.Segments; ++Seg)
    {
        // Straight run from one port to the other, in the pipe's own space, cut into Segments pieces.
        UFGPipeConnectionComponent *From = Seg == 0 ? RunFrom : Cast<AFGBuildablePipeline>(Pipelines.Last())->GetPipeConnection1();
        UFGPipeConnectionComponent *To = Seg == Rig.Segments - 1 ? RunTo : nullptr;
        const FVector A = RunFrom->GetComponentLocation(), B = RunTo->GetComponentLocation();
        const FVector Start = FMath::Lerp(A, B, double(Seg) / Rig.Segments), End = FMath::Lerp(A, B, double(Seg + 1) / Rig.Segments);
        const FTransform T(FRotationMatrix::MakeFromX(End - Start).Rotator(), Start);
        const FVector Local = T.InverseTransformPosition(End);
        AFGBuildablePipeline *Pipe = Cast<AFGBuildablePipeline>(SpawnBuildable(World, PipeClass, T, [&](AFGBuildable *B) {
            if (TArray<FSplinePointData> *Spline = Cast<AFGBuildablePipeline>(B)->GetMutableSplinePointData())
                *Spline = {FSplinePointData(FVector::ZeroVector, Local), FSplinePointData(Local, Local)};
        }));
        if (!Pipe || Pipe->GetPipeConnections().Num() < 2)
        {
            UE_LOG(LogPipeFlowTest, Error, TEXT("%s: pipe spawn failed (%s, %d connections)"), *Rig.Name, *GetNameSafe(Pipe),
                   Pipe ? Pipe->GetPipeConnections().Num() : -1);
            return false;
        }
        UE_LOG(LogPipeFlowTest, Display, TEXT("  pipe %s: ends %s / %s, ports at %s / %s"), *Pipe->GetName(), *Start.ToString(), *End.ToString(),
               *Pipe->GetPipeConnection0()->GetComponentLocation().ToString(), *Pipe->GetPipeConnection1()->GetComponentLocation().ToString());
        Connect(From, Pipe->GetPipeConnection0());
        if (To)
            Connect(Pipe->GetPipeConnection1(), To);
        Pipelines.Add(Pipe);
    }
    // Parts: pipes first, junction last.
    Pipelines.Append(Rig.Parts);
    Rig.Parts = Pipelines;
    for (AActor *Part : Rig.Parts)
    {
        Rig.BaseMaxContent.Add(Cast<IFGFluidIntegrantInterface>(Part)->GetFluidBox()->MaxContent);
        Rig.BaseOverfill.Add(Cast<IFGFluidIntegrantInterface>(Part)->GetFluidBox()->MaxOverfillPct);
    }

    // Each end sits level with the pipe it joins (box Z is in metres), so it adds no head of its own.
    FFluidBox &PipeA = *Cast<IFGFluidIntegrantInterface>(Rig.Parts[0])->GetFluidBox();
    for (APipeFlowTestEnd *End : {Rig.Source, Rig.Sink})
    {
        const float Z = End->GetActorLocation().Z / 100.f;
        End->Box.Z = End->Box.LowZ = End->Box.HighZ = Z;
        End->Box.Height = PipeA.Height, End->Box.LaminarHeight = PipeA.LaminarHeight;
    }
    Rig.Source->Box.AddedPressure = Rig.SourceHead;

    // Limits in before the network is (re)built, in case it caches them.
    Apply(Rig);
    if (Rig.HyperTier && Rig.MiddleVolume > 0 && Rig.Middle != EMiddle::None)
    {
        FFluidBox *M = Cast<IFGFluidIntegrantInterface>(Rig.Parts.Last())->GetFluidBox();
        M->MaxContent = M->MaxContent / (Rig.Middle == EMiddle::Pump ? 20.f : 10.f) * Rig.MiddleVolume; // the mod's own scale undone
    }
    TArray<IFGFluidIntegrantInterface *> All = {Rig.Source, Rig.Sink};
    for (AActor *Part : Rig.Parts)
        All.Add(Cast<IFGFluidIntegrantInterface>(Part));
    TSet<int32> Before, After;
    for (IFGFluidIntegrantInterface *I : All)
        Before.Add(I->GetPipeConnections()[0]->GetPipeNetworkID());
    for (IFGFluidIntegrantInterface *I : All)
        Pipes->UnregisterFluidIntegrant(I);
    for (IFGFluidIntegrantInterface *I : All)
        Pipes->RegisterFluidIntegrant(I);
    for (IFGFluidIntegrantInterface *I : All)
        After.Add(I->GetPipeConnections()[0]->GetPipeNetworkID());
    const int32 Network = Rig.Source->Pipe->GetPipeNetworkID();
    Pipes->TrySetNetworkFluidDescriptor(Network, Water);
    Rig.Source->Box.Content = Rig.Source->Box.MaxContent;

    UE_LOG(LogPipeFlowTest, Display, TEXT("Built %s at %.0f/min: networks before %s, after %s; %d parts"), *Rig.Name, Rig.Limit * 60.f,
           *FString::JoinBy(Before, TEXT(","), [](int32 V) { return FString::FromInt(V); }),
           *FString::JoinBy(After, TEXT(","), [](int32 V) { return FString::FromInt(V); }), Rig.Parts.Num());
    for (int32 i = 0; i < Rig.Parts.Num(); ++i)
        UE_LOG(LogPipeFlowTest, Display, TEXT("  part %d %s: base max %.2f, %s"), i, *Rig.Parts[i]->GetClass()->GetName(), Rig.BaseMaxContent[i],
               *BoxText(Cast<IFGFluidIntegrantInterface>(Rig.Parts[i])->GetFluidBox()));
    return After.Num() == 1;
}
