#include "AcCore/AcCreateObject.h"
#include "AcCore/AcDatNames.h"
#include "AcCore/AcItemNames.h"

#include <cassert>
#include <memory>

int main()
{
	AcCore::FPublicWeenieDesc Item{};
	Item.Name.Text = "Practice Shield";
	assert(AcCore::FormatItemDisplayName(Item) == "Practice Shield");
	Item.MaterialType = 78;
	assert(AcCore::FormatItemDisplayName(Item) == "Practice Shield");

	Item.MaterialType = 63;
	assert(AcCore::FormatItemDisplayName(Item) == "Silver Practice Shield");
	assert(Item.Name.Text == "Practice Shield");
	Item.Name.Text = "  Silver Practice Shield Silver\t";
	assert(AcCore::FormatItemDisplayName(Item) == "Silver Practice Shield");
	Item.Name.Text = "silver Guide";
	assert(AcCore::FormatItemDisplayName(Item) == "Silver silver Guide");

	Item.MaterialType = 4;
	Item.Name.Text = "Practice Cloak";
	assert(AcCore::FormatItemDisplayName(Item) == "Linen Practice Cloak");
	Item.MaterialType = 76;
	Item.Name.Text = "Practice Bow";
	assert(AcCore::FormatItemDisplayName(Item) == "Pine Practice Bow");

	// A stack of more than one is named in the plural, with the same material prefix (#5706).
	AcCore::FPublicWeenieDesc Stack{};
	Stack.Name.Text = "Pyreal";
	Stack.PluralName.Text = "Pyreals";
	assert(AcCore::FormatItemStackName(Stack, 1) == "Pyreal");
	assert(AcCore::FormatItemStackName(Stack, 25) == "Pyreals");
	Stack.MaterialType = 63;
	Stack.Name.Text = "Ingot";
	Stack.PluralName.Text = "Ingots";
	assert(AcCore::FormatItemStackName(Stack, 2) == "Silver Ingots");
	Stack.PluralName.Text.clear();
	assert(AcCore::FormatItemStackName(Stack, 2) == "Silver Ingots");
	Stack.MaterialType = 0;
	Stack.Name.Text = "Arrow";
	assert(AcCore::FormatItemStackName(Stack, 0) == "Arrow");
	assert(AcCore::FormatItemStackName(Stack, 1) == "Arrow");
	assert(AcCore::FormatItemStackName(Stack, 1000) == "Arrows");
	Stack.Name.Text = "Box";
	assert(AcCore::FormatItemStackName(Stack, 2) == "Boxes");
	Stack.Name.Text = "Glass";
	assert(AcCore::FormatItemStackName(Stack, 2) == "Glasses");
	Stack.Name.Text = "BOX";
	assert(AcCore::FormatItemStackName(Stack, 2) == "BOXs");
	Stack.Name.Text = "Fish";
	assert(AcCore::FormatItemStackName(Stack, 2) == "Fishs");
	Stack.PluralName.Text = "Fish";
	assert(AcCore::FormatItemStackName(Stack, 2) == "Fish");
	Stack.PluralName.Text.clear();
	Stack.WirePrimaryMask = 1;
	assert(AcCore::FormatItemStackName(Stack, 2).empty());
	Stack.WirePrimaryMask = 0;
	Stack.Name.Text.clear();
	assert(AcCore::FormatItemStackName(Stack, 2).empty());

	// A server's DATs name materials of their own and rename retail's (#9044).
	auto Names = std::make_shared<AcCore::FDatNames>();
	Names->Materials = {{0, "Undef"}, {60, "Gold"}, {63, "Moonsilver"}, {78, "Star Metal"}};
	AcCore::SetSessionDatNames(Names);
	assert(AcCore::GetMaterialName(0).empty() && AcCore::GetMaterialName(60) == "Gold");
	assert(AcCore::GetMaterialName(63) == "Moonsilver" && AcCore::GetMaterialName(64) == "Steel");
	Item.MaterialType = 78;
	Item.Name.Text = "Practice Bow";
	assert(AcCore::FormatItemDisplayName(Item) == "Star Metal Practice Bow");
	AcCore::SetSessionDatNames(nullptr);
	assert(AcCore::GetMaterialName(63) == "Silver" && AcCore::GetMaterialName(78).empty());
	// The same word spelled plainer keeps our spelling.
	assert(AcCore::ChooseDatName({{2, "Gharundim"}}, 2, "Gharu'ndim") == "Gharu'ndim");
	assert(AcCore::ChooseDatName({{6, "Clockwork"}}, 6, "Gear Knight") == "Clockwork");
}
