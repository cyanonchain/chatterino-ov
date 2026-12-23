// node tools/ovtv-catalog.mjs path/to/ovtv-api/ids.json
import { readFile, writeFile } from "node:fs/promises";

const ids = JSON.parse(await readFile(process.argv[2], "utf8"));
const response = await fetch("https://7tv.io/v3/gql", {
  method: "POST",
  headers: { "Content-Type": "application/json" },
  body: JSON.stringify({
    query: "{ cosmetics { paints { id name } badges { id name } } }",
  }),
});
const { data } = await response.json();
const catalog = {};
for (const slot of ["paints", "badges", "twitch", "ffz", "chatterino"]) {
  const names = new Map(
    data.cosmetics[slot]?.map(({ id, name }) => [id, name])
  );
  const ffz = ["", "Developer", "Bot", "Supporter", "Subwoofer"];
  catalog[slot] = Object.fromEntries(
    ids[slot].sort().map((id) => {
      const key = id.split(":").pop();
      const name =
        slot === "ffz" ? ffz[key] : (names.get(id) ?? key.replaceAll("-", " "));
      return [id, name];
    })
  );
}
await writeFile(
  new URL("../src/providers/ovtv/catalog.json", import.meta.url),
  JSON.stringify(catalog, null, 2) + "\n"
);
