// In-game checks, compiled only into scripts/self-test.sh builds (HYPERPIPES_SELFTEST=1). On a fresh dedicated server, about 5 s after
// the world starts: builds Flux pipes for made-up players and Hyper Valves, splits and merges some, puts them in a blueprint and places
// it, and logs "SELFTEST pass/FAIL" lines, ending with "SELFTEST done". On a save made after that and loaded again, checks every limit
// came back, ending with "SELFTEST loaded". Never ship it.
struct FHyperpipesSelfTest
{
    static void Check(bool bPass, const FString &What) { UE_LOG(LogHyperpipes, Display, TEXT("SELFTEST %s: %s"), bPass ? TEXT("pass") : TEXT("FAIL"), *What); }
    /** The limit the simulation uses, not just the one on record. */
    static int32 Rate(const AFGBuildablePipeline *Pipe) { return Pipe ? FMath::RoundToInt(const_cast<AFGBuildablePipeline *>(Pipe)->GetFluidBox()->FlowLimit * 60.f) : -1; }
    static void Runs(const AFGBuildablePipeline *Pipe, int32 Want, const TCHAR *What)
    {
        const bool bAll = Pipe && Rate(Pipe) == Want && FMath::RoundToInt(CurrentPerMinute(Pipe)) == Want && FMath::RoundToInt(Pipe->GetFlowLimit() * 60.f) == Want;
        Check(bAll, FString::Printf(TEXT("%s: %d a minute (want %d)"), What, Rate(Pipe), Want));
    }
    static FString Settings(const AFGBuildablePipelinePump *Valve)
    {
        const FHyperpipesValveRecord *Known = ValveRecord(Valve);
        return !Known ? FString(TEXT("none")) : FString::Printf(TEXT("%.0f/%.0f%%"), Known->Limit * 60.f, Known->Threshold < 0.f ? -1.f : Known->Threshold * 100.f);
    }
    /** The game only makes handles for players who joined: this lays one out by hand (service, index into its player table). */
    static FPlayerInfoHandle Player(int32 Number)
    {
        struct { uint8 Service; int32 Index; } Raw{1, Number};
        static_assert(sizeof(Raw) == sizeof(FPlayerInfoHandle));
        FPlayerInfoHandle Handle;
        FMemory::Memcpy(&Handle, &Raw, sizeof(Raw));
        return Handle;
    }
    /** A 20 m Flux pipe, connected and marked with its builder after the "constructed" event, as the build gun does. */
    static AFGBuildablePipeline *Pipe(UWorld *World, const FVector &At, const FPlayerInfoHandle &By, AFGBuildablePipeline *After = nullptr)
    {
        const FTransform T(FRotator::ZeroRotator, At);
        auto *Out = Cast<AFGBuildablePipeline>(AFGBuildableSubsystem::Get(World)->BeginSpawnBuildable(FluxClass, T));
        if (!Out)
            return nullptr;
        const FVector Along(2000, 0, 0);
        *Out->GetMutableSplinePointData() = {FSplinePointData(FVector::ZeroVector, Along), FSplinePointData(Along, Along)};
        Out->FinishSpawning(T);
        if (After)
            Out->GetPipeConnection0()->SetConnection(After->GetPipeConnection1());
        Out->BuiltBy = By;
        return Out;
    }
    static AFGBuildablePipelinePump *Valve(UWorld *World, UClass *Class, const FVector &At)
    {
        const FTransform T(FRotator::ZeroRotator, At);
        AFGBuildable *Out = AFGBuildableSubsystem::Get(World)->BeginSpawnBuildable(Class, T);
        if (Out)
            Out->FinishSpawning(T);
        return Cast<AFGBuildablePipelinePump>(Out);
    }
    static void Later(AHyperpipesSubsystem *Store, TFunction<void()> Then)
    {
        FTimerHandle Timer;
        Store->GetWorldTimerManager().SetTimer(Timer, FTimerDelegate::CreateWeakLambda(Store, MoveTemp(Then)), 1.f, false);
    }
    static FString Joined(TArray<FString> List)
    {
        List.Sort();
        return FString::Join(List, TEXT(", "));
    }
    static void Typed()
    {
        const TPair<const TCHAR *, float> Cases[] = {
            {TEXT("7.5"), 8}, {TEXT("7,5"), 8}, {TEXT("1200"), 1200}, {TEXT("1,200"), 1200}, {TEXT("1.200"), 1200}, {TEXT("60 000"), 60000},
            {TEXT("60\u00A0000"), 60000}, {TEXT("60\u202F000"), 60000}, {TEXT("60'000"), 60000}, {TEXT("60\u2019000"), 60000}, {TEXT("1,234.4"), 1234},
            {TEXT("1.234,6"), 1235}, {TEXT("1,234,567"), 1234567}, {TEXT("1200.25"), 1200}, {TEXT("0"), 0}, {TEXT("0.4"), 0}, {TEXT("-5"), -1},
            {TEXT("1.2.3"), -1}, {TEXT("12a"), -1}, {TEXT("1e3"), -1}, {TEXT("."), -1}, {TEXT(" "), -1}, {TEXT(""), -1}};
        for (const auto &[Text, Want] : Cases)
            Check(TypedNumber(Text) == Want, FString::Printf(TEXT("typed \"%s\": %.0f (want %.0f)"), Text, TypedNumber(Text), Want));
    }
    static void Count(AHyperpipesSubsystem *Store, const TCHAR *When)
    {
        TArray<FString> Rates, Valves;
        for (TActorIterator<AFGBuildablePipeline> It(Store->GetWorld()); It; ++It)
            if (IsFlux(*It) && IsValid(*It))
                Rates.Add(FString::FromInt(Rate(*It)));
        for (TActorIterator<AFGBuildablePipelinePump> It(Store->GetWorld()); It; ++It)
            if (IsValve(*It) && IsValid(*It))
                Valves.Add(Settings(*It));
        // Ours, the blueprint's copies, and player B's last pipe.
        Check(Joined(Rates) == TEXT("1200, 1200, 30000, 30000, 30000, 6000, 6000, 6000, 6000, 7770, 7770"), FString(When) + TEXT(" pipes: ") + Joined(Rates));
        Check(Joined(Valves) == TEXT("0/-1%, 0/-1%, 15000/-1%, 15000/-1%, 9000/5%, 9000/5%, 9000/75%, 9000/75%, none, none, none, none"),
              FString(When) + TEXT(" valves: ") + Joined(Valves));
    }
    static void Run(AHyperpipesSubsystem *Store)
    {
        const FPlayerInfoHandle A = Player(101), B = Player(102), C = Player(103);
        if (Store->PlayerLimits.Num())
        {
            Check(FMath::RoundToInt(Store->NewRunLimit(A) * 60.f) == 6000, TEXT("loaded: player A's last limit"));
            Check(FMath::RoundToInt(Store->NewRunLimit(B) * 60.f) == 30000, TEXT("loaded: player B's last limit"));
            Count(Store, TEXT("loaded"));
            UE_LOG(LogHyperpipes, Display, TEXT("SELFTEST loaded"));
            return;
        }
        Typed();
        if (const auto *Widget = FindFProperty<FSoftClassProperty>(AFGBuildable::StaticClass(), TEXT("mInteractWidgetSoftClass")))
        {
            const FString Path = Widget->GetPropertyValue_InContainer(FluxClass->GetDefaultObject()).ToString();
            Check(Path.Contains(TEXT("Widget_PipelineInspector")), TEXT("a Flux's own window: ") + Path);
        }
        UWorld *World = Store->GetWorld();
        const FVector At(0, 0, 60000);
        const auto Row = [At](int32 Number) { return At + FVector(0, 1000 * Number, 0); };
        // Two players type a limit, then each builds.
        Store->Remember(A, 6000.f);
        Store->Remember(B, 30000.f);
        AFGBuildablePipeline *ByA = Pipe(World, Row(0), A), *ByB = Pipe(World, Row(1), B), *ByC = Pipe(World, Row(2), C);
        // B builds onto A's run.
        AFGBuildablePipeline *OnA = Pipe(World, Row(0) + FVector(2000, 0, 0), B, ByA);
        AFGBuildablePipelinePump *Limited = Valve(World, ValveClass, Row(4)), *Shut = Valve(World, ValveClass, Row(5)), *Unset = Valve(World, ValveClass, Row(6));
        // 5% is the game's own value of the field that carries a threshold in a blueprint.
        AFGBuildablePipelinePump *At75 = Valve(World, OverflowClass, Row(7)), *At5 = Valve(World, OverflowClass, Row(8)), *UnsetOverflow = Valve(World, OverflowClass, Row(9));
        Store->SetValve(Limited, 15000.f, -1.f);
        Store->SetValve(Shut, 0.f, -1.f);
        Store->SetValve(At75, 9000.f, 75.f);
        Store->SetValve(At5, 9000.f, 5.f);
        Later(Store, [=] {
            Runs(ByA, 6000, TEXT("player A's new run"));
            Runs(ByB, 30000, TEXT("player B's new run"));
            Runs(ByC, 1200, TEXT("new run of a player who never typed a limit"));
            Check(OnA && JoinedFlux(OnA->GetPipeConnection0()) == ByA, TEXT("B's pipe is joined to A's"));
            Runs(OnA, 6000, TEXT("player B's pipe on A's run"));
            Check(!Store->Shown.ContainsByPredicate([ByC](const FHyperpipesRecord &Each) { return Each.Pipe == ByC; }) && Store->Shown.Num() == 3,
                  FString::Printf(TEXT("clients are sent %d pipes, not the one at the default (want 3)"), Store->Shown.Num()));
            Check(FMath::IsNearlyEqual(Limited->GetFluidBox()->FlowLimit * 60.f, 15000.f, 1.f), TEXT("a valve set to 15,000 has ticked and runs at it"));
            // One typed over the most a Flux takes is held to it; then set again, split as a junction does, and merged again.
            AFGBuildablePipeline *Set = Pipe(World, Row(3), A);
            Store->SetRunLimit(Set, 77700.f);
            Runs(Set, 60000, TEXT("typed over the most"));
            Store->SetRunLimit(Set, 7770.f);
            const TArray<AFGBuildablePipeline *> Pieces = AFGBuildablePipeline::Split(Set, 1000.f, true);
            Check(Pieces.Num() == 2, FString::Printf(TEXT("split into %d (want 2)"), Pieces.Num()));
            Later(Store, [=] {
                for (const AFGBuildablePipeline *Piece : Pieces)
                    Runs(Piece, 7770, TEXT("piece of a split pipe"));
                AFGBuildablePipeline *Whole = AFGBuildablePipeline::Merge(Pieces);
                Later(Store, [=] {
                    Runs(Whole, 7770, TEXT("merged pipe"));
                    // A blueprint of all of it, one run at exactly 1,200, the Flux class's own limit.
                    auto *Blueprints = AFGBlueprintSubsystem::Get(World);
                    FBlueprintRecord Record;
                    Record.BlueprintName = TEXT("HyperpipesSelfTest");
                    FBlueprintHeader Header = Blueprints->WriteBlueprintToArchive(Record, FTransform(At),
                                                                                  {ByA, OnA, ByB, Whole, ByC, Limited, Shut, Unset, At75, At5, UnsetOverflow}, FIntVector(4, 4, 4));
                    Blueprints->EnumerateBlueprints(); // or the game doesn't know the file it just wrote
                    UFGBlueprintDescriptor *Descriptor = Blueprints->CreateBlueprintDescriptor(Record, Header);
                    TArray<AFGBuildable *> Placed;
                    Blueprints->LoadStoredBlueprint(Descriptor, FTransform(At + FVector(0, 20000, 0)), Placed);
                    Check(Placed.Num() == 11, FString::Printf(TEXT("blueprint placed %d buildings (want 11)"), Placed.Num()));
                    AFGBuildablePipeline *Next = Pipe(World, Row(10), B);
                    TArray<TWeakObjectPtr<AFGBuildable>> Copies;
                    for (AFGBuildable *Each : Placed)
                        Copies.Add(Each);
                    Later(Store, [=] {
                        TArray<FString> Rates, Valves;
                        for (const TWeakObjectPtr<AFGBuildable> &Each : Copies)
                            if (const auto *Flux = Cast<AFGBuildablePipeline>(Each.Get()))
                                Rates.Add(FString::FromInt(Rate(Flux)));
                            else if (const auto *Pump = Cast<AFGBuildablePipelinePump>(Each.Get()))
                                Valves.Add(Settings(Pump));
                        Check(Joined(Rates) == TEXT("1200, 30000, 6000, 6000, 7770"), TEXT("blueprint pipes: ") + Joined(Rates));
                        Check(Joined(Valves) == TEXT("0/-1%, 15000/-1%, 9000/5%, 9000/75%, none, none"), TEXT("blueprint valves: ") + Joined(Valves));
                        Runs(Next, 30000, TEXT("player B's next new run"));
                        Count(Store, TEXT("before saving"));
                        UE_LOG(LogHyperpipes, Display, TEXT("SELFTEST done"));
                    });
                });
            });
        });
    }
};
