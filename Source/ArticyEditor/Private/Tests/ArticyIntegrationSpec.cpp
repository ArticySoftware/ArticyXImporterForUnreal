//
// Copyright (c) 2026 articy Software GmbH & Co. KG. All rights reserved.
//

#include "Misc/AutomationTest.h"
#include "ArticyDatabase.h"
#include "ArticyGlobalVariables.h"
#include "ArticyObject.h"
#include "ArticyEntity.h"
#include "ArticyFlowClasses.h"
#include "ArticyHelpers.h"
#include "ArticyTextExtension.h"
#include "ArticyTypeSystem.h"
#include "ArticyFlowPlayer.h"
#include "ArticyExpressoScripts.h"
#include "ArticyObjectNotificationManager.h"
#include "ArticyPluginSettings.h"
#include "Interfaces/ArticyObjectWithDisplayName.h"
#include "Interfaces/ArticyObjectWithMenuText.h"
#include "Interfaces/ArticyObjectWithSpeaker.h"
#include "Interfaces/ArticyObjectWithStageDirections.h"
#include "Interfaces/ArticyObjectWithText.h"
#include "ArticyHierarchyManager.h"
#include "ArticyImportStatus.h"
#include "Slate/DatabaseView/SArticyDatabaseView.h"
#include "ArticyBuiltinTypes.h"
#include "ArticyTestIntegrationListener.h"
#include "GameFramework/Actor.h"
#include "Editor.h"
#include "Engine/World.h"

#if WITH_AUTOMATION_TESTS

// Integration tests: these need a host project that has already imported articy content
// (a generated database + global variables). They are written against the objects and
// variables named below, which come from the ManiacManfred demo project - a project built
// on different articy content will not have them, so each test says what it needs and is
// skipped with a warning when that is missing. The code only touches the plugin's
// base-class API, so the plugin itself never depends on the generated game module.
namespace
{
	// The demo content these tests are written against.
	const TCHAR* DemoFlowFragment = TEXT("FFr_Lobby");
	const TCHAR* DemoDialogue = TEXT("Dlg_TheTherapist");
	const TCHAR* DemoEntity = TEXT("Chr_Hamster");
	const TCHAR* DemoEntityProperty = TEXT("ZIndex");
	const TCHAR* DemoTextObject = TEXT("FFr_Cell");
	const TCHAR* DemoTextPart = TEXT("padded cell");
	const TCHAR* DemoFragmentWithMenuText = TEXT("DFr_077D21C0");
	const TCHAR* DemoFragmentWithoutMenuText = TEXT("DFr_0092C8D0");
	const TCHAR* DemoVarNamespace = TEXT("GameState");
	const TCHAR* DemoVarName = TEXT("awake");

	UWorld* GetIntegrationWorld()
	{
		return GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	}

	FString MissingContentMessage(const FString& What)
	{
		return FString::Printf(TEXT("Skipped: '%s' is not in this project's imported articy content."), *What);
	}
}

// Category deliberately avoids the "Articy" substring so the unit runner (which runs
// "Automation RunTests Articy", a substring match) does not pick these up.
BEGIN_DEFINE_SPEC(FArticyIntegrationSpec, "AXImporter.Integration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FArticyIntegrationSpec)

void FArticyIntegrationSpec::Define()
{
	Describe("Database", [this]()
	{
		It("loads the imported database and exposes objects", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB))
				return;

			// The precondition for everything below: a project with nothing imported fails
			// here rather than reporting a skip for each individual piece of demo content.
			const TArray<UArticyObject*> Objects = DB->GetObjectsOfClass(UArticyObject::StaticClass());
			TestTrue(TEXT("database has objects - has articy content been imported?"), Objects.Num() > 0);
		});

		It("finds a known object by its technical name", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB))
				return;

			UArticyObject* Lobby = DB->GetObjectByName(FName(DemoFlowFragment));
			if (!Lobby)
			{
				AddWarning(MissingContentMessage(DemoFlowFragment));
				return;
			}

			TestEqual(TEXT("technical name matches"), Lobby->GetTechnicalName().ToString(), FString(DemoFlowFragment));
		});
	});

	Describe("GlobalVariables", [this]()
	{
		It("reads a known boolean variable from the imported GVs", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyGlobalVariables* GV = UArticyGlobalVariables::GetDefault(World);
			if (!TestNotNull(TEXT("global variables"), GV))
				return;

			// An unknown name resolves to bSucceeded == false rather than a value, so this
			// reports missing content instead of asserting on whatever the default was.
			bool bSucceeded = false;
			GV->GetBoolVariable(FArticyGvName(FName(DemoVarNamespace), FName(DemoVarName)), bSucceeded);
			if (!bSucceeded)
			{
				AddWarning(MissingContentMessage(FString::Printf(TEXT("%s.%s"), DemoVarNamespace, DemoVarName)));
				return;
			}

			TestTrue(TEXT("GameState.awake resolved"), bSucceeded);
		});

		It("sets and reads back a boolean variable", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyGlobalVariables* GV = UArticyGlobalVariables::GetDefault(World);
			if (!TestNotNull(TEXT("global variables"), GV))
				return;

			const FArticyGvName Awake{ FName(DemoVarNamespace), FName(DemoVarName) };
			bool bOk = false;
			const bool bOriginal = GV->GetBoolVariable(Awake, bOk);
			if (!bOk)
			{
				AddWarning(MissingContentMessage(FString::Printf(TEXT("%s.%s"), DemoVarNamespace, DemoVarName)));
				return;
			}

			GV->SetBoolVariable(Awake, true);
			TestTrue(TEXT("reads true after set"), GV->GetBoolVariable(Awake, bOk));

			GV->SetBoolVariable(Awake, false);
			TestFalse(TEXT("reads false after set"), GV->GetBoolVariable(Awake, bOk));

			GV->SetBoolVariable(Awake, bOriginal); // restore
		});
	});

	Describe("Text resolution", [this]()
	{
		It("resolves a [Namespace.Variable] token against the live GVs", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			// Ensure GVs are loaded for this world.
			UArticyGlobalVariables* GV = UArticyGlobalVariables::GetDefault(World);
			if (!TestNotNull(TEXT("global variables"), GV))
				return;

			bool bSucceeded = false;
			GV->GetBoolVariable(FArticyGvName(FName(DemoVarNamespace), FName(DemoVarName)), bSucceeded);
			if (!bSucceeded)
			{
				AddWarning(MissingContentMessage(FString::Printf(TEXT("%s.%s"), DemoVarNamespace, DemoVarName)));
				return;
			}

			const FText Format = FText::FromString(FString::Printf(TEXT("[%s.%s]"), DemoVarNamespace, DemoVarName));
			const FText Result = UArticyTextExtension::Get()->Resolve(World, &Format);

			// The token must have been replaced with the variable's (localized) value.
			TestFalse(TEXT("token was replaced"), Result.ToString().Contains(TEXT("[")));
			TestFalse(TEXT("result not empty"), Result.ToString().IsEmpty());
		});

		It("resolves an [Object.Property] token to the object's property value", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			// Prime the persistent database clone (GetObjectProperty resolves through it).
			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB))
				return;

			if (!DB->GetObjectByName(FName(DemoEntity)))
			{
				AddWarning(MissingContentMessage(DemoEntity));
				return;
			}

			// Chr_Hamster has ZIndex 4.0 in the demo; the token resolves it via the object property path.
			const FString Token = FString::Printf(TEXT("%s.%s"), DemoEntity, DemoEntityProperty);
			const FText Format = FText::FromString(FString::Printf(TEXT("[%s]"), *Token));
			const FString Res = UArticyTextExtension::Get()->Resolve(World, &Format).ToString();

			// On lookup failure the resolver returns the raw source name; a real value differs from it.
			TestNotEqual(TEXT("resolved, not the raw fallback"), Res, Token);
			TestTrue(TEXT("looks like the z-index value"), Res.Contains(TEXT("4")));
		});

		It("resolves $Self against the object a text is resolved for", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB))
				return;

			UArticyObject* Entity = DB->GetObjectByName(FName(DemoEntity));
			if (!Entity)
			{
				AddWarning(MissingContentMessage(DemoEntity));
				return;
			}

			// $Self is the context object; its base property must match what the object reports.
			const FString ViaSelf = UArticyTextExtension::Get()->Resolve(Entity, FString::Printf(TEXT("[$Self.%s]"), DemoEntityProperty)).ToString();
			const FString ViaName = UArticyTextExtension::Get()->Resolve(Entity, FString::Printf(TEXT("[%s.%s]"), DemoEntity, DemoEntityProperty)).ToString();
			TestEqual(TEXT("$Self reads the same property"), ViaSelf, ViaName);
			TestFalse(TEXT("resolved to a value"), ViaSelf.IsEmpty());

			// A bare object token shows the display name, the same one the interface returns.
			const IArticyObjectWithDisplayName* WithDisplayName = Cast<IArticyObjectWithDisplayName>(Entity);
			if (!TestNotNull(TEXT("entity has a display name"), WithDisplayName))
				return;
			TestEqual(TEXT("bare object token is the display name"),
				UArticyTextExtension::Get()->Resolve(Entity, FString(TEXT("[$Self]"))).ToString(),
				WithDisplayName->GetDisplayName().ToString());
			TestEqual(TEXT("technical name lookup matches"),
				UArticyTextExtension::Get()->Resolve(Entity, FString::Printf(TEXT("[%s]"), DemoEntity)).ToString(),
				WithDisplayName->GetDisplayName().ToString());
		});

		It("resolves $Speaker on a dialogue fragment of the demo dialogue", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB))
				return;

			UArticyObject* Dialogue = DB->GetObjectByName(FName(DemoDialogue));
			if (!Dialogue)
			{
				AddWarning(MissingContentMessage(DemoDialogue));
				return;
			}

			// Find a fragment with a speaker among the dialogue's children.
			UArticyObject* Fragment = nullptr;
			for (const TWeakObjectPtr<UArticyObject>& Child : Dialogue->GetChildren())
			{
				const IArticyObjectWithSpeaker* WithSpeaker = Child.IsValid() ? Cast<IArticyObjectWithSpeaker>(Child.Get()) : nullptr;
				if (WithSpeaker && !WithSpeaker->GetSpeakerId().IsNull())
				{
					Fragment = Child.Get();
					break;
				}
			}
			if (!Fragment)
			{
				AddWarning(MissingContentMessage(TEXT("a dialogue fragment with a speaker")));
				return;
			}

			UArticyObject* Speaker = Cast<IArticyObjectWithSpeaker>(Fragment)->GetSpeaker();
			const IArticyObjectWithDisplayName* SpeakerName = Speaker ? Cast<IArticyObjectWithDisplayName>(Speaker) : nullptr;
			if (!TestNotNull(TEXT("speaker with display name"), SpeakerName))
				return;

			TestEqual(TEXT("$Speaker is the fragment's speaker"),
				UArticyTextExtension::Get()->Resolve(Fragment, FString(TEXT("[$Speaker]"))).ToString(),
				SpeakerName->GetDisplayName().ToString());
		});

		It("keeps escaped brackets and drops invalid tokens in generated texts", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			const UArticyPluginSettings* Settings = UArticyPluginSettings::Get();
			if (!TestNotNull(TEXT("settings"), Settings) || !Settings->bAllowInvalidTokens)
			{
				AddWarning(TEXT("Allow invalid tokens is off in this project; skipping."));
				return;
			}

			TestEqual(TEXT("escape"), UArticyTextExtension::Get()->Resolve(World, FString(TEXT("a \\[b\\] c"))).ToString(), FString(TEXT("a [b] c")));
			TestEqual(TEXT("invalid token dropped"), UArticyTextExtension::Get()->Resolve(World, FString(TEXT("a [No.Such.Thing] c"))).ToString(), FString(TEXT("a  c")));
		});

		It("reads $Type information from the generated type system", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyTypeSystem* TypeSystem = UArticyTypeSystem::Get();
			if (!TestNotNull(TEXT("type system"), TypeSystem))
				return;
			if (TypeSystem->Types.Num() == 0)
			{
				AddWarning(TEXT("The type system has no types - has the project been imported since the type system asset was added?"));
				return;
			}

			// Any type with a technical name must report it through $Type.
			FString TypeName;
			for (const auto& Pair : TypeSystem->Types)
			{
				if (!Pair.Value.TechnicalName.IsEmpty())
				{
					TypeName = Pair.Key;
					break;
				}
			}
			if (!TestFalse(TEXT("a type with a technical name exists"), TypeName.IsEmpty()))
				return;

			const FString Token = FString::Printf(TEXT("[$Type.%s.TechnicalName]"), *TypeName);
			TestEqual(TEXT("$Type technical name"), UArticyTextExtension::Get()->Resolve(World, Token).ToString(),
				TypeSystem->Types[TypeName].TechnicalName);
		});
	});

	Describe("Type system", [this]()
	{
		It("populates the type map from the imported project", [this]()
		{
			UArticyTypeSystem* TypeSystem = UArticyTypeSystem::Get();
			if (!TestNotNull(TEXT("type system"), TypeSystem))
				return;

			TestTrue(TEXT("types imported - has the project been reimported since upgrading?"),
				TypeSystem->Types.Num() > 0);
		});

		It("gives an imported object a non-empty type", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB))
				return;

			UArticyObject* Entity = DB->GetObjectByName(FName(DemoEntity));
			if (!Entity)
			{
				AddWarning(MissingContentMessage(DemoEntity));
				return;
			}

			const FArticyType Type = Entity->GetArticyType();
			TestFalse(TEXT("has a technical name"), Type.TechnicalName.IsEmpty());
			TestTrue(TEXT("has properties"), Type.GetProperties().Num() > 0);

			// The property the object-property test reads must be described by the type.
			TestEqual(TEXT("property is described"), Type.GetProperty(DemoEntityProperty).TechnicalName,
				FString(DemoEntityProperty));
		});
	});

	Describe("Hierarchy", [this]()
	{
		It("exposes the imported project tree", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB) || !TestNotNull(TEXT("project hierarchy"), DB->GetProjectHierarchy()))
				return;

			UArticyHierarchyNode* Root = DB->GetProjectHierarchy()->GetProjectNode();
			if (!TestNotNull(TEXT("project node - has the project been reimported since hierarchy support was added?"), Root))
				return;

			TestEqual(TEXT("root type"), Root->GetArticyType(), FString(TEXT("Project")));
			TestTrue(TEXT("root has no parent"), Root->GetParent().IsNull());
			TestTrue(TEXT("root has children"), Root->GetChildren().Num() > 0);
		});

		It("resolves a known object and walks up to the project node", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB))
				return;

			UArticyObject* Lobby = DB->GetObjectByName(FName(DemoFlowFragment));
			if (!Lobby)
			{
				AddWarning(MissingContentMessage(DemoFlowFragment));
				return;
			}

			UArticyHierarchyManager* Hierarchy = DB->GetProjectHierarchy();
			UArticyHierarchyNode* Node = Hierarchy ? Hierarchy->GetHierarchyInfo(Lobby->GetId()) : nullptr;
			if (!TestNotNull(TEXT("hierarchy node for the object"), Node))
				return;

			TestEqual(TEXT("technical name"), Node->GetTechnicalName(), FString(DemoFlowFragment));
			TestEqual(TEXT("type"), Node->GetArticyType(), FString(TEXT("FlowFragment")));
			TestTrue(TEXT("node resolves to the database object"), Node->GetObject() == Lobby);
			TestTrue(TEXT("hierarchy parent matches object parent"), Node->GetParent() == Lobby->GetParentID());

			// Every node's parent chain ends at the project node.
			int32 Depth = 0;
			UArticyHierarchyNode* Current = Node;
			while (Current && !Current->GetParent().IsNull() && Depth < 1000)
			{
				Current = Hierarchy->GetHierarchyInfo(Current->GetParent());
				++Depth;
			}
			TestTrue(TEXT("reached the project node"), Current == Hierarchy->GetProjectNode());
		});
	});

	Describe("Flow player", [this]()
	{
		It("sets a dialogue start node and explores its branches", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB))
				return;

			UArticyObject* StartNode = DB->GetObjectByName(FName(DemoDialogue));
			if (!StartNode)
			{
				AddWarning(MissingContentMessage(DemoDialogue));
				return;
			}

			// Host the flow player component on a throwaway actor in the world.
			AActor* Actor = World->SpawnActor<AActor>();
			if (!TestNotNull(TEXT("actor"), Actor))
				return;

			UArticyFlowPlayer* Player = NewObject<UArticyFlowPlayer>(Actor);
			Player->RegisterComponent();

			// Synchronously sets the cursor and explores to the next pause nodes
			// (default PauseOn = DialogueFragment).
			Player->SetStartNodeById(StartNode->GetId());

			TestNotNull(TEXT("cursor set"), Player->GetCursor().GetObject());
			TestTrue(TEXT("explored to branches"), Player->GetAvailableBranches().Num() > 0);

			Actor->Destroy();
		});

		It("reports the object the cursor is on as the current object", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB))
				return;

			UArticyObject* StartNode = DB->GetObjectByName(FName(DemoDialogue));
			if (!StartNode)
			{
				AddWarning(MissingContentMessage(DemoDialogue));
				return;
			}

			AActor* Actor = World->SpawnActor<AActor>();
			if (!TestNotNull(TEXT("actor"), Actor))
				return;

			UArticyFlowPlayer* Player = NewObject<UArticyFlowPlayer>(Actor);
			Player->RegisterComponent();
			TestTrue(TEXT("empty before the start node is set"), Player->GetCurrentObject().GetId().IsNull());

			Player->SetStartNodeById(StartNode->GetId());

			UObject* CursorObject = Player->GetCursor().GetObject();
			TestTrue(TEXT("resolves to the object of the cursor"), CursorObject != nullptr && Player->GetCurrentObject().GetObject(World) == CursorObject);

			Actor->Destroy();
		});

		It("advances the cursor by playing a branch", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB))
				return;

			UArticyObject* StartNode = DB->GetObjectByName(FName(DemoDialogue));
			if (!StartNode)
			{
				AddWarning(MissingContentMessage(DemoDialogue));
				return;
			}

			AActor* Actor = World->SpawnActor<AActor>();
			if (!TestNotNull(TEXT("actor"), Actor))
				return;

			UArticyFlowPlayer* Player = NewObject<UArticyFlowPlayer>(Actor);
			Player->RegisterComponent();
			Player->SetStartNodeById(StartNode->GetId());

			if (!TestTrue(TEXT("has a branch to play"), Player->GetAvailableBranches().Num() > 0))
			{
				Actor->Destroy();
				return;
			}

			const UObject* CursorBefore = Player->GetCursor().GetObject();

			// Play() enqueues the branch; OnTick drains the queue, executing the
			// branch's node scripts and advancing the cursor to the branch target.
			Player->Play(0);
			Player->OnTick(0.0f);

			const UObject* CursorAfter = Player->GetCursor().GetObject();
			TestNotNull(TEXT("cursor after play"), CursorAfter);
			TestTrue(TEXT("cursor advanced"), CursorAfter != CursorBefore);

			Actor->Destroy();
		});

		It("pauses on the connections between nodes", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB))
				return;

			UArticyObject* StartNode = DB->GetObjectByName(FName(DemoDialogue));
			if (!StartNode)
			{
				AddWarning(MissingContentMessage(DemoDialogue));
				return;
			}

			AActor* Actor = World->SpawnActor<AActor>();
			if (!TestNotNull(TEXT("actor"), Actor))
				return;

			UArticyFlowPlayer* Player = NewObject<UArticyFlowPlayer>(Actor);
			Player->RegisterComponent();

			// Connections are not nodes, so they are only visited when they are the pause type
			Player->SetPauseOn(EArticyPausableType::Connection);
			Player->SetStartNodeById(StartNode->GetId());

			if (!TestTrue(TEXT("explored to a connection"), Player->GetAvailableBranches().Num() > 0))
			{
				Actor->Destroy();
				return;
			}

			for (const FArticyBranch& Branch : Player->GetAvailableBranches())
			{
				TestNotNull(TEXT("branch target is a connection"), Cast<UArticyOutgoingConnection>(Branch.GetTarget().GetObject()));
			}

			// Playing it puts the cursor on the connection, which then has to carry on into its target
			Player->Play(0);
			Player->OnTick(0.0f);

			TestNotNull(TEXT("cursor is a connection"), Cast<UArticyOutgoingConnection>(Player->GetCursor().GetObject()));
			TestTrue(TEXT("exploration continues past the connection"), Player->GetAvailableBranches().Num() > 0);

			Actor->Destroy();
		});

		It("reports the branches again on a continuous recalculation, without advancing the flow", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB))
				return;

			UArticyObject* StartNode = DB->GetObjectByName(FName(DemoDialogue));
			if (!StartNode)
			{
				AddWarning(MissingContentMessage(DemoDialogue));
				return;
			}

			AActor* Actor = World->SpawnActor<AActor>();
			if (!TestNotNull(TEXT("actor"), Actor))
				return;

			UArticyFlowPlayer* Player = NewObject<UArticyFlowPlayer>(Actor);
			Player->RegisterComponent();
			Player->SetStartNodeById(StartNode->GetId());

			// Setting the start node fast-forwards to the first pause node, which queues a branch
			Player->OnTick(0.0f);

			const UObject* Cursor = Player->GetCursor().GetObject();
			const int32 BranchCount = Player->GetAvailableBranches().Num();
			if (!TestTrue(TEXT("explored to branches"), BranchCount > 0))
			{
				Actor->Destroy();
				return;
			}

			UArticyTestIntegrationListener* Listener = NewObject<UArticyTestIntegrationListener>(Actor);
			Player->OnPlayerPaused.AddDynamic(Listener, &UArticyTestIntegrationListener::HandlePlayerPaused);
			Player->OnBranchesUpdated.AddDynamic(Listener, &UArticyTestIntegrationListener::HandleBranchesUpdated);

			Player->bContinuouslyRecalculateBranches = true;
			Player->ContinuouslyRecalculateInterval = 0.1f;
			Player->OnTick(1.0f);

			TestEqual(TEXT("branches reported once"), Listener->BranchesUpdatedCount, 1);
			TestEqual(TEXT("reported all of them"), Listener->LastBranchCount, BranchCount);
			TestEqual(TEXT("without pausing again"), Listener->PausedCount, 0);
			TestTrue(TEXT("cursor stayed put"), Player->GetCursor().GetObject() == Cursor);
			TestEqual(TEXT("same branches"), Player->GetAvailableBranches().Num(), BranchCount);

			Actor->Destroy();
		});

		It("broadcasts the paused and branches-updated callbacks on demand", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB))
				return;

			UArticyObject* StartNode = DB->GetObjectByName(FName(DemoDialogue));
			if (!StartNode)
			{
				AddWarning(MissingContentMessage(DemoDialogue));
				return;
			}

			AActor* Actor = World->SpawnActor<AActor>();
			if (!TestNotNull(TEXT("actor"), Actor))
				return;

			UArticyFlowPlayer* Player = NewObject<UArticyFlowPlayer>(Actor);
			Player->RegisterComponent();
			Player->SetStartNodeById(StartNode->GetId());

			UArticyTestIntegrationListener* Listener = NewObject<UArticyTestIntegrationListener>(Actor);
			Player->OnPlayerPaused.AddDynamic(Listener, &UArticyTestIntegrationListener::HandlePlayerPaused);
			Player->OnBranchesUpdated.AddDynamic(Listener, &UArticyTestIntegrationListener::HandleBranchesUpdated);

			// A UI that was created after the flow player already paused can ask for the state again
			Player->BroadcastPlayerPaused();
			Player->BroadcastBranchesUpdated();

			TestEqual(TEXT("paused once"), Listener->PausedCount, 1);
			TestTrue(TEXT("on the current cursor"), Listener->LastPausedOn.GetObject() == Player->GetCursor().GetObject());
			TestEqual(TEXT("branches reported once"), Listener->BranchesUpdatedCount, 1);
			TestEqual(TEXT("with the current branches"), Listener->LastBranchCount, Player->GetAvailableBranches().Num());

			Actor->Destroy();
		});
	});

	Describe("Clones", [this]()
	{
		// The database clone is shared by every test in this run, so each test starts from a
		// known state rather than from whatever the previous one left behind.
		It("hands out consecutive instance ids, skipping the gaps that next-free fills", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB))
				return;

			UArticyObject* Entity = DB->GetObjectByName(FName(DemoEntity));
			if (!Entity)
			{
				AddWarning(MissingContentMessage(DemoEntity));
				return;
			}

			DB->RemoveAllClonesByName(FName(DemoEntity));

			UArticyObject* First = DB->CloneWithConsecutiveInstanceIdFromByName(FName(DemoEntity));
			UArticyObject* Second = DB->CloneWithConsecutiveInstanceIdFromByName(FName(DemoEntity));

			if (!TestNotNull(TEXT("first clone"), First) || !TestNotNull(TEXT("second clone"), Second))
				return;

			TestEqual(TEXT("first instance id"), static_cast<int32>(First->GetCloneId()), 1);
			TestEqual(TEXT("second instance id"), static_cast<int32>(Second->GetCloneId()), 2);

			// The freed id 1 is filled by ArticyCloneId::NextFree, but not by a consecutive clone
			TestTrue(TEXT("first clone removed"), DB->RemoveCloneByName(FName(DemoEntity), 1));

			UArticyObject* Third = DB->CloneWithConsecutiveInstanceIdFromByName(FName(DemoEntity));
			TestEqual(TEXT("consecutive id skips the gap"), static_cast<int32>(Third ? Third->GetCloneId() : 0), 3);

			UArticyObject* Gap = DB->CloneFromByName(FName(DemoEntity), ArticyCloneId::NextFree);
			TestEqual(TEXT("next free id fills the gap"), static_cast<int32>(Gap ? Gap->GetCloneId() : 0), 1);

			DB->RemoveAllClonesByName(FName(DemoEntity));
		});

		It("stops resolving a clone once it is removed", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB))
				return;

			UArticyObject* Entity = DB->GetObjectByName(FName(DemoEntity));
			if (!Entity)
			{
				AddWarning(MissingContentMessage(DemoEntity));
				return;
			}

			DB->RemoveAllClonesByName(FName(DemoEntity));

			UArticyObject* Clone = DB->CloneFromByName(FName(DemoEntity), 42);
			if (!TestNotNull(TEXT("clone"), Clone))
				return;

			TestNotNull(TEXT("clone is resolvable"), DB->GetObjectByName(FName(DemoEntity), 42));
			TestEqual(TEXT("clone ids"), DB->GetCloneIdsByName(FName(DemoEntity)).Num(), 2);

			TestTrue(TEXT("removed"), DB->RemoveCloneByName(FName(DemoEntity), 42));

			TestNull(TEXT("clone is gone"), DB->GetObjectByName(FName(DemoEntity), 42));
			TestNotNull(TEXT("original is untouched"), DB->GetObjectByName(FName(DemoEntity)));
			TestEqual(TEXT("clone ids"), DB->GetCloneIdsByName(FName(DemoEntity)).Num(), 1);
		});

		It("removes every clone of an object and every clone in the database", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB))
				return;

			UArticyObject* Entity = DB->GetObjectByName(FName(DemoEntity));
			UArticyObject* Fragment = DB->GetObjectByName(FName(DemoFlowFragment));
			if (!Entity || !Fragment)
			{
				AddWarning(MissingContentMessage(Entity ? DemoFlowFragment : DemoEntity));
				return;
			}

			DB->RemoveAllClonesInDatabase();

			DB->CloneFromByName(FName(DemoEntity), 1);
			DB->CloneFromByName(FName(DemoEntity), 2);
			TestEqual(TEXT("clones of the entity went"), DB->RemoveAllClonesByName(FName(DemoEntity)), 2);
			TestEqual(TEXT("only the original is left"), DB->GetCloneIdsByName(FName(DemoEntity)).Num(), 1);

			DB->CloneFromByName(FName(DemoEntity), 1);
			DB->CloneFromByName(FName(DemoFlowFragment), 1);
			TestEqual(TEXT("clones across the database went"), DB->RemoveAllClonesInDatabase(), 2);
			TestEqual(TEXT("entity has only its original"), DB->GetCloneIdsByName(FName(DemoEntity)).Num(), 1);
			TestEqual(TEXT("fragment has only its original"), DB->GetCloneIdsByName(FName(DemoFlowFragment)).Num(), 1);
		});

		It("refuses to remove clones while a flow player is exploring", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB))
				return;

			UArticyObject* Entity = DB->GetObjectByName(FName(DemoEntity));
			if (!Entity)
			{
				AddWarning(MissingContentMessage(DemoEntity));
				return;
			}

			DB->RemoveAllClonesByName(FName(DemoEntity));
			if (!TestNotNull(TEXT("clone"), DB->CloneFromByName(FName(DemoEntity), 1)))
				return;

			AActor* Actor = World->SpawnActor<AActor>();
			if (!TestNotNull(TEXT("actor"), Actor))
				return;

			UArticyFlowPlayer* Player = NewObject<UArticyFlowPlayer>(Actor);
			Player->RegisterComponent();

			AddExpectedError(TEXT("Cannot remove clones while a shadow state is open"), EAutomationExpectedErrorFlags::Contains, 2);

			// A shadow copy taken in here registers a callback into the entry that holds it, so
			// removing entries now would leave that callback pointing at freed memory.
			Player->ShadowedOperation([&]()
			{
				TestFalse(TEXT("remove clone is refused"), DB->RemoveCloneByName(FName(DemoEntity), 1));
				TestEqual(TEXT("remove all clones is refused"), DB->RemoveAllClonesByName(FName(DemoEntity)), 0);
			});

			TestNotNull(TEXT("clone survived"), DB->GetObjectByName(FName(DemoEntity), 1));
			TestTrue(TEXT("and can be removed afterwards"), DB->RemoveCloneByName(FName(DemoEntity), 1));

			Actor->Destroy();
		});
	});

	Describe("Object notifications", [this]()
	{
		// The tests write the value a property already has, to leave the shared database as it is
		It("tells listeners for an object, its class and its type metadata about a property set by a script", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB))
				return;

			UArticyObject* Entity = DB->GetObjectByName(FName(DemoEntity));
			if (!Entity)
			{
				AddWarning(MissingContentMessage(DemoEntity));
				return;
			}

			UArticyObjectNotificationManager* Notifications = UArticyObjectNotificationManager::Get(World);
			if (!TestNotNull(TEXT("notification manager"), Notifications))
				return;
			TestTrue(TEXT("is the one of the database"), Notifications == DB->GetObjectNotifications());

			int32 ForObject = 0;
			int32 ForClass = 0;
			int32 ForType = 0;
			int32 ForOtherProperty = 0;
			UArticyBaseObject* Reported = nullptr;

			TArray<FArticyListenerHandle> Handles;
			Handles.Add(Notifications->AddListener(Entity, DemoEntityProperty, [&](const FArticyChangedProperty& Changed) { ++ForObject; Reported = Changed.ObjectReference; }));
			Handles.Add(Notifications->AddListener(Entity->GetClass(), DemoEntityProperty, [&](const FArticyChangedProperty&) { ++ForClass; }));
			Handles.Add(Notifications->AddListener(Entity, TEXT("NoSuchProperty"), [&](const FArticyChangedProperty&) { ++ForOtherProperty; }));

			// Only projects imported since the type system was added have type metadata
			const FArticyType EntityType = Entity->GetArticyType();
			const bool bHasTypeMetadata = !EntityType.CPPType.IsEmpty();
			if (bHasTypeMetadata)
				Handles.Add(Notifications->AddListener(EntityType, DemoEntityProperty, [&](const FArticyChangedProperty&) { ++ForType; }));
			else
				AddWarning(MissingContentMessage(FString::Printf(TEXT("type metadata of %s"), DemoEntity)));

			ExpressoType(Entity, DemoEntityProperty).SetValue(Entity, DemoEntityProperty);

			TestEqual(TEXT("object listener calls"), ForObject, 1);
			TestEqual(TEXT("class listener calls"), ForClass, 1);
			TestEqual(TEXT("type metadata listener calls"), ForType, bHasTypeMetadata ? 1 : 0);
			TestEqual(TEXT("calls for another property"), ForOtherProperty, 0);
			TestTrue(TEXT("reported object"), Reported == Entity);

			for (const FArticyListenerHandle& Handle : Handles)
				TestTrue(TEXT("listener removed"), Notifications->RemoveListener(Handle));
		});

		It("stays silent while a flow player explores", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB))
				return;

			if (!DB->GetObjectByName(FName(DemoEntity)))
			{
				AddWarning(MissingContentMessage(DemoEntity));
				return;
			}

			AActor* Actor = World->SpawnActor<AActor>();
			if (!TestNotNull(TEXT("actor"), Actor))
				return;

			UArticyFlowPlayer* Player = NewObject<UArticyFlowPlayer>(Actor);
			Player->RegisterComponent();

			int32 Calls = 0;
			UArticyObjectNotificationManager* Notifications = DB->GetObjectNotifications();
			const FArticyListenerHandle Handle = Notifications->AddListener(DemoEntityProperty, [&Calls](const FArticyChangedProperty&) { ++Calls; });

			// The database hands out shadow copies in here
			Player->ShadowedOperation([&]()
			{
				UArticyObject* Shadow = DB->GetObjectByName(FName(DemoEntity));
				ExpressoType(Shadow, DemoEntityProperty).SetValue(Shadow, DemoEntityProperty);
			});
			TestEqual(TEXT("calls while exploring"), Calls, 0);

			UArticyObject* Entity = DB->GetObjectByName(FName(DemoEntity));
			ExpressoType(Entity, DemoEntityProperty).SetValue(Entity, DemoEntityProperty);
			TestEqual(TEXT("calls afterwards"), Calls, 1);

			Notifications->RemoveListener(Handle);
			Actor->Destroy();
		});
	});

	Describe("Database view", [this]()
	{
		It("finds the import of the project complete", [this]()
		{
			const FArticyImportFacts Facts = FArticyImportFacts::Gather();
			if (!Facts.bHasImportData)
			{
				AddWarning(MissingContentMessage(TEXT("import data")));
				return;
			}

			TestTrue(TEXT("was imported"), Facts.bHasPriorImport);
			TestTrue(TEXT("has generated code"), Facts.bHasGeneratedCode);
			TestTrue(TEXT("has generated assets"), Facts.bHasGeneratedAssets);
			TestFalse(TEXT("project name is empty"), Facts.ProjectName.IsEmpty());
			TestTrue(TEXT("is not reported as broken"), !FArticyImportStatus::Evaluate(Facts).IsError());
		});

		It("lists the imported objects and filters them", [this]()
		{
			UArticyObject* Entity = UArticyObject::FindAsset(FString(DemoEntity));
			if (!Entity)
			{
				AddWarning(MissingContentMessage(DemoEntity));
				return;
			}

			// Filled by hand, so the test does not ask GitHub for updates
			const TSharedRef<SArticyDatabaseView> View = SNew(SArticyDatabaseView).bLiveData(false);
			View->Refresh();
			TestTrue(TEXT("lists objects"), View->GetNumObjects() > 0);

			View->SetFilterText(FText::FromString(DemoEntity));
			TestTrue(TEXT("finds the entity"), View->GetNumVisibleObjects() >= 1);
			TestTrue(TEXT("hides other objects"), View->GetNumVisibleObjects() < View->GetNumObjects());

			View->SelectObject(Entity);
			TestTrue(TEXT("selects the entity"), View->GetSelectedObject() == Entity);
		});
	});

	Describe("Object filtering", [this]()
	{
		It("returns every object for an empty filter", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB))
				return;

			TestEqual(TEXT("all objects"), DB->FilterObjects(FString()).Num(), DB->GetAllObjects().Num());
		});

		It("finds an entity by a part of its technical name, by its id and by its display name", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB))
				return;

			UArticyObject* Hamster = DB->GetObjectByName(FName(DemoEntity));
			if (!Hamster)
			{
				AddWarning(MissingContentMessage(DemoEntity));
				return;
			}

			TestTrue(TEXT("technical name part"), DB->FilterObjects(FString(DemoEntity).Left(7)).Contains(Hamster));
			TestTrue(TEXT("hex id"), DB->FilterObjects(ArticyHelpers::Uint64ToHex(Hamster->GetId().Get())).Contains(Hamster));

			// The localized display name is what a user would type.
			const FString DisplayName = Cast<IArticyObjectWithDisplayName>(Hamster)->GetDisplayName().ToString();
			TestFalse(TEXT("has a display name"), DisplayName.IsEmpty());
			TestTrue(TEXT("display name"), DB->FilterObjects(DisplayName).Contains(Hamster));
		});

		It("finds a flow fragment by a part of its text", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB))
				return;

			UArticyObject* Cell = DB->GetObjectByName(FName(DemoTextObject));
			if (!Cell)
			{
				AddWarning(MissingContentMessage(DemoTextObject));
				return;
			}

			TestTrue(TEXT("text part"), DB->FilterObjects(DemoTextPart).Contains(Cell));
		});

		It("narrows a class query with FilterObjectsBasedOn", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB))
				return;

			UArticyObject* Hamster = DB->GetObjectByName(FName(DemoEntity));
			if (!Hamster)
			{
				AddWarning(MissingContentMessage(DemoEntity));
				return;
			}

			const TArray<UArticyObject*> Entities = DB->GetObjectsOfClass(UArticyEntity::StaticClass());
			const TArray<UArticyObject*> Found = UArticyDatabase::FilterObjectsBasedOn(Entities, DemoEntity);

			TestTrue(TEXT("found"), Found.Contains(Hamster));
			TestTrue(TEXT("narrower than the class query"), Found.Num() < Entities.Num());
			for (const UArticyObject* Object : Found)
			{
				TestTrue(TEXT("still an entity"), Object->IsA(UArticyEntity::StaticClass()));
			}
		});
	});

	// The demo has both kinds: Hub.DisplayName and StageDirections are plain ArticyStrings,
	// Entity.DisplayName is a localizable one. A kind mismatch means the project needs a reimport.
	Describe("Text properties", [this]()
	{
		It("reads a hub's plain display name without localizing it", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB))
				return;

			UArticyObject* Hub = nullptr;
			for (UArticyObject* Candidate : DB->GetObjectsOfClass(UArticyHub::StaticClass()))
			{
				IArticyObjectWithDisplayName* Named = Cast<IArticyObjectWithDisplayName>(Candidate);
				if (Named && !Named->GetDisplayName().IsEmpty())
				{
					Hub = Candidate;
					break;
				}
			}
			if (!Hub)
			{
				AddWarning(MissingContentMessage(TEXT("a Hub with a display name")));
				return;
			}

			const FProperty* Property = Hub->GetProperty(FName(TEXT("DisplayName")));
			TestTrue(TEXT("Hub.DisplayName is generated as FString"),
				ArticyHelpers::GetTextPropertyKind(Property) == ArticyHelpers::EArticyTextPropertyKind::PlainString);

			const FString Shown = Cast<IArticyObjectWithDisplayName>(Hub)->GetDisplayName().ToString();
			TestEqual(TEXT("plain value shown as is"), Shown, ArticyHelpers::GetTextPropertyKey(Hub, Property));
		});

		It("localizes an entity's display name instead of showing its key", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB))
				return;

			UArticyObject* Hamster = DB->GetObjectByName(FName(DemoEntity));
			if (!Hamster)
			{
				AddWarning(MissingContentMessage(DemoEntity));
				return;
			}

			const FProperty* Property = Hamster->GetProperty(FName(TEXT("DisplayName")));
			TestTrue(TEXT("Entity.DisplayName is generated as FText"),
				ArticyHelpers::GetTextPropertyKind(Property) == ArticyHelpers::EArticyTextPropertyKind::LocalizedText);

			const FString Key = ArticyHelpers::GetTextPropertyKey(Hamster, Property);
			TestEqual(TEXT("key"), Key, FString(DemoEntity) + TEXT(".DisplayName"));

			const FString Shown = Cast<IArticyObjectWithDisplayName>(Hamster)->GetDisplayName().ToString();
			TestFalse(TEXT("not empty"), Shown.IsEmpty());
			TestNotEqual(TEXT("localized, not the key"), Shown, Key);
		});

		It("resolves an [Object.DisplayName] token to the localized name, not the key", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB))
				return;

			UArticyObject* Hamster = DB->GetObjectByName(FName(DemoEntity));
			if (!Hamster)
			{
				AddWarning(MissingContentMessage(DemoEntity));
				return;
			}

			const FText Format = FText::FromString(FString::Printf(TEXT("[%s.DisplayName]"), DemoEntity));
			const FString Resolved = UArticyTextExtension::Get()->Resolve(World, &Format).ToString();
			TestEqual(TEXT("token shows the display name"), Resolved,
				Cast<IArticyObjectWithDisplayName>(Hamster)->GetDisplayName().ToString());
		});

		It("reads a dialogue fragment's plain stage directions and finds no VO asset", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB))
				return;

			const TArray<UArticyObject*> Fragments = DB->GetObjectsOfClass(UArticyDialogueFragment::StaticClass());
			if (Fragments.Num() == 0)
			{
				AddWarning(MissingContentMessage(TEXT("a DialogueFragment")));
				return;
			}
			UArticyObject* Fragment = Fragments[0];

			TestTrue(TEXT("StageDirections is generated as FString"),
				ArticyHelpers::GetTextPropertyKind(Fragment->GetProperty(FName(TEXT("StageDirections"))))
				== ArticyHelpers::EArticyTextPropertyKind::PlainString);
			TestEqual(TEXT("stage directions"), Cast<IArticyObjectWithStageDirections>(Fragment)->GetStageDirections().ToString(),
				ArticyHelpers::GetTextPropertyKey(Fragment, Fragment->GetProperty(FName(TEXT("StageDirections")))));

			// The demo ships no voice-over, so the lookup must come back empty rather than crash.
			TestNull(TEXT("no VO asset"), Cast<IArticyObjectWithText>(Fragment)->GetVOAsset(World));
		});

		It("tells a dialogue fragment with a menu text from one without", [this]()
		{
			UWorld* World = GetIntegrationWorld();
			if (!TestNotNull(TEXT("editor world"), World))
				return;

			UArticyDatabase* DB = UArticyDatabase::Get(World);
			if (!TestNotNull(TEXT("database"), DB))
				return;

			UArticyObject* With = DB->GetObjectByName(FName(DemoFragmentWithMenuText));
			UArticyObject* Without = DB->GetObjectByName(FName(DemoFragmentWithoutMenuText));
			IArticyObjectWithMenuText* WithMenu = Cast<IArticyObjectWithMenuText>(With);
			IArticyObjectWithMenuText* WithoutMenu = Cast<IArticyObjectWithMenuText>(Without);
			if (!WithMenu || !WithoutMenu)
			{
				AddWarning(MissingContentMessage(FString::Printf(TEXT("%s and %s"), DemoFragmentWithMenuText, DemoFragmentWithoutMenuText)));
				return;
			}

			const FString Key = ArticyHelpers::GetTextPropertyKey(With, With->GetProperty(FName(TEXT("MenuText"))));
			const FString Shown = WithMenu->GetMenuText().ToString();
			TestTrue(TEXT("has a menu text"), WithMenu->HasMenuText());
			TestNotEqual(TEXT("localized, not the key"), Shown, Key);
			TestNotEqual(TEXT("not the backup"), Shown, FString(TEXT("...")));

			TestFalse(TEXT("has no menu text"), WithoutMenu->HasMenuText());
			TestEqual(TEXT("backup"), WithoutMenu->GetMenuText().ToString(), FString(TEXT("...")));
		});

		// NOTE: UArticyBaseObject::ArticyType is not a UPROPERTY, so the export type recorded at
		// import never reaches a loaded package and [Object.Property.$Type] stays unresolved.
	});
}

#endif // WITH_AUTOMATION_TESTS
