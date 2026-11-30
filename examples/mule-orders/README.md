# Mule Orders source-linking example

This deliberately small Mule 4 application exercises Design-It's source links across XML flows,
RAML, DataWeave, and Java. Open the architecture file from the repository root:

```sh
./build/design-it examples/mule-orders/orders-design.dit.txt
```

Select a node and press `gf` (or right-click it) to open the linked implementation in
`$DESIGN_IT_EDITOR`. Press `gx` to open the same line on GitHub. The diagram's `root="../.."`
resolves every local link from the repository root even though the diagram lives in this folder.

The application is an illustrative integration fixture. With Maven credentials for the MuleSoft
repositories it can be checked with `mvn test` or run from Anypoint Studio. Copy
`src/main/resources/config/local.yaml` to a deployment-specific configuration and supply the three
secure properties listed in `mule-artifact.json`.
