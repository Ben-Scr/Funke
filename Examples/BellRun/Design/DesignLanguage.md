# Bell Run visual direction

## View from the pier

1. Frame the ball low in a wide perspective view. Keep the next bell above its silhouette and the horizon level as the ball spins.
2. Wrap a broad cream stripe around the vermilion ball so rotation is legible even at walking speed.
3. Give every brass bell a wide lip and a visible clapper. Hang it within striking distance under a simple timber frame. Keep the supports outside the racing line.
4. Use broad planes of turquoise water and quiet islands to separate the wooden route from the background. The striped lighthouse is the only tall landmark.

## Materials and light

Use the [sunny harbor palette](palette.json). Reserve gold for targets, earned progress and the lit beacon. Use warm sunlight from the upper left and cool contact shadows to show the height of the ball above the deck. Separate glossy painted enamel, satin brass and matte timber through highlights. Keep planks flush, with bevels on visible edges and a smooth collision surface beneath.

For production, model the reusable sections, ball, bell and lighthouse in Blender. Keep editable scene sources and export runtime meshes from them.

## HUD and motion

At 1920 × 1080, place three 48-unit bell icons in the upper left with a 40-unit margin. Use a dark blue backing, cream outlines for pending bells and solid gold for struck bells. The icons match the flared silhouette of the physical bells. No running text or speedometer.

On contact, pop the new icon to 115% and settle over 0.18 seconds. Let the physical swing, pitched sound and short spark burst convey impact. Keep the camera steady. A struck bell keeps a small lit star on its frame so the route remains readable when turning back.

Use a rounded bold sans for the finish title (56 units) and the **Roll again** button (30 units). Give the button a cream face and navy type, with a short bottom edge that sinks on press. Keep the lit lighthouse visible behind the result.
