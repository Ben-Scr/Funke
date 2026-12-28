# Scroll views

A **Scroll Rect** moves one child rectangle, the content, inside a visible area, the viewport. Mouse drag, touch drag and the mouse wheel scroll it. A drag that starts on a button inside the list cancels that button's click.

## Structure

```text
ScrollView   RectTransform, Image, Interactable, Scroll Rect
├─ Viewport  RectTransform, Image, Mask
│  └─ Content  RectTransform (top anchor, pivot top), Vertical Layout Group, Content Size Fitter
│     └─ rows
└─ Scrollbar Vertical  RectTransform, Image, Interactable, Scrollbar
   └─ Handle  RectTransform, Image, Interactable
```

**UI > Scroll View** in the editor's create-entity menu creates this hierarchy and fills in every reference. A shorter form also works: put the Mask on the scroll view itself and make **Content** its direct child. The scroll view then acts as its own viewport.

## References

**Content** and **Viewport** may stay empty. The engine fills them each frame:

| Field | When empty |
| --- | --- |
| Viewport | The parent of the content below the scroll view, if Content is set. Otherwise the child named `Viewport`, or the first child with a Mask. If none is found, the scroll view itself is the viewport. |
| Content | The child of the viewport named `Content`, otherwise its first child with a RectTransform. Without a viewport, the same lookup runs on the scroll view's own children and skips scrollbars. |
| Horizontal / Vertical Scrollbar | The child named `Scrollbar Horizontal` / `Scrollbar Vertical`. |

Content never resolves to the scroll view or to the viewport. A saved reference to either one is cleared and resolved again. Before this fix, a reference saved by the older lookup could leave both fields on the same rectangle. C# `ScrollRect.Content` and `ScrollRect.Viewport` return the resolved entities, including in `OnStart`.

## Scrollbars

The scrollbar and the content move each other: scrolling places the handle, and dragging the handle or clicking the track above or below it scrolls the content. The handle needs its own Interactable to be dragged. **Direction** decides where **Value** 0 is, not where the handle stands. With *Top To Bottom*, 0 is the start of the list; with *Bottom To Top*, 1 is. The same applies to *Left To Right* and *Right To Left*, and to the scrollbar of a multiline Input Field.

## Sizes

Anchor the content at the top with its pivot at the top. Its height is the scroll range plus the viewport height. A Content Size Fitter over a layout group keeps that height up to date. Scrolling moves the content's Y position from 0 to *content height − viewport height*. **Movement Type** decides what happens at the ends: Unrestricted, Elastic (springs back) or Clamped.

## Clipping

A Mask clips the rows to the viewport. A Mask on an Image with a transparent shape, such as a rounded 9-slice panel, clips by the Image as drawn. For sliced and tiled Images, the corners keep their border size. See [Resizable UI images](../Assets/Resizable-UI-Images.md#masks).
