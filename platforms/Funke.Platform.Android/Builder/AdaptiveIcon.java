// Builds the adaptive launcher icon layers from the game's square app icon: AdaptiveIcon <icon.png> <res-dir>.
// Runs as a single-file source program on the build's JDK, so the builder needs no Python imaging library.
// Prints "background=#AARRGGBB": the icon's border colour when the border is opaque, else fully transparent;
// and "foreground=#AARRGGBB": the mean colour of its opaque pixels.

import java.awt.Graphics2D;
import java.awt.RenderingHints;
import java.awt.image.BufferedImage;
import java.io.File;
import javax.imageio.ImageIO;

public final class AdaptiveIcon {
    // Adaptive icon layers are 108 dp; launchers mask the centre 72 dp, so the icon fills exactly that area.
    private static final int LAYER_DP = 108;
    private static final int VISIBLE_DP = 72;
    private static final String[] BUCKETS = { "mdpi", "hdpi", "xhdpi", "xxhdpi", "xxxhdpi" };
    private static final double[] DENSITIES = { 1.0, 1.5, 2.0, 3.0, 4.0 };

    public static void main(String[] args) throws Exception {
        if (args.length != 2) throw new IllegalArgumentException("usage: AdaptiveIcon <icon.png> <res-dir>");
        BufferedImage source = ImageIO.read(new File(args[0]));
        if (source == null) throw new IllegalArgumentException("not a readable image: " + args[0]);
        source = convert(source, BufferedImage.TYPE_INT_ARGB_PRE);

        for (int i = 0; i < BUCKETS.length; ++i) {
            int layer = (int) Math.round(LAYER_DP * DENSITIES[i]);
            int visible = (int) Math.round(VISIBLE_DP * DENSITIES[i]);
            double fit = (double) visible / Math.max(source.getWidth(), source.getHeight());
            int w = Math.max(1, (int) Math.round(source.getWidth() * fit));
            int h = Math.max(1, (int) Math.round(source.getHeight() * fit));
            BufferedImage scaled = scale(source, w, h);

            BufferedImage canvas = new BufferedImage(layer, layer, BufferedImage.TYPE_INT_ARGB_PRE);
            Graphics2D g = canvas.createGraphics();
            g.drawImage(scaled, (layer - w) / 2, (layer - h) / 2, null);
            g.dispose();

            File dir = new File(args[1], "mipmap-" + BUCKETS[i]);
            if (!dir.isDirectory() && !dir.mkdirs()) throw new IllegalStateException("cannot create " + dir);
            ImageIO.write(convert(canvas, BufferedImage.TYPE_INT_ARGB), "png", new File(dir, "ic_launcher_foreground.png"));
        }
        BufferedImage argb = convert(source, BufferedImage.TYPE_INT_ARGB);
        System.out.println(String.format("background=#%08X", borderColor(argb)));
        System.out.println(String.format("foreground=#%08X", averageColor(argb)));
    }

    // Mean colour of the mostly opaque pixels: what the icon looks like at a glance on the launch screen.
    private static int averageColor(BufferedImage image) {
        long r = 0, g = 0, b = 0, opaque = 0;
        for (int y = 0; y < image.getHeight(); ++y) for (int x = 0; x < image.getWidth(); ++x) {
            int argb = image.getRGB(x, y);
            if ((argb >>> 24) < 128) continue;
            r += (argb >> 16) & 0xFF; g += (argb >> 8) & 0xFF; b += argb & 0xFF; ++opaque;
        }
        if (opaque == 0) return 0;
        return 0xFF000000 | (int) (r / opaque) << 16 | (int) (g / opaque) << 8 | (int) (b / opaque);
    }

    // Upscaling goes through whole-number nearest-neighbour first so pixel-art icons keep an even grid;
    // downscaling halves step by step, since one bilinear step over a large ratio skips source pixels.
    private static BufferedImage scale(BufferedImage image, int w, int h) {
        if (w > image.getWidth() && h > image.getHeight()) {
            int factor = Math.min(w / image.getWidth(), h / image.getHeight());
            if (factor > 1) image = draw(image, image.getWidth() * factor, image.getHeight() * factor, false);
        }
        while (image.getWidth() / 2 >= w && image.getHeight() / 2 >= h)
            image = draw(image, image.getWidth() / 2, image.getHeight() / 2, true);
        return image.getWidth() == w && image.getHeight() == h ? image : draw(image, w, h, true);
    }

    private static BufferedImage draw(BufferedImage image, int w, int h, boolean smooth) {
        BufferedImage out = new BufferedImage(w, h, BufferedImage.TYPE_INT_ARGB_PRE);
        Graphics2D g = out.createGraphics();
        g.setRenderingHint(RenderingHints.KEY_INTERPOLATION, smooth
            ? RenderingHints.VALUE_INTERPOLATION_BILINEAR : RenderingHints.VALUE_INTERPOLATION_NEAREST_NEIGHBOR);
        g.setRenderingHint(RenderingHints.KEY_RENDERING, RenderingHints.VALUE_RENDER_QUALITY);
        g.drawImage(image, 0, 0, w, h, null);
        g.dispose();
        return out;
    }

    private static BufferedImage convert(BufferedImage image, int type) {
        if (image.getType() == type) return image;
        BufferedImage out = new BufferedImage(image.getWidth(), image.getHeight(), type);
        Graphics2D g = out.createGraphics();
        g.drawImage(image, 0, 0, null);
        g.dispose();
        return out;
    }

    // Shows only where the foreground does not reach: launcher motion (parallax, open animation) and transparent
    // icon pixels. A transparent icon keeps a transparent background instead of the launcher's white plate.
    private static int borderColor(BufferedImage image) {
        int width = image.getWidth(), height = image.getHeight();
        long r = 0, g = 0, b = 0, opaque = 0, count = 0;
        for (int x = 0; x < width; ++x) for (int y : new int[] { 0, height - 1 }) {
            int argb = image.getRGB(x, y);
            ++count;
            if ((argb >>> 24) < 250) continue;
            r += (argb >> 16) & 0xFF; g += (argb >> 8) & 0xFF; b += argb & 0xFF; ++opaque;
        }
        for (int y = 1; y < height - 1; ++y) for (int x : new int[] { 0, width - 1 }) {
            int argb = image.getRGB(x, y);
            ++count;
            if ((argb >>> 24) < 250) continue;
            r += (argb >> 16) & 0xFF; g += (argb >> 8) & 0xFF; b += argb & 0xFF; ++opaque;
        }
        if (opaque * 10 < count * 9) return 0;
        return 0xFF000000 | (int) (r / opaque) << 16 | (int) (g / opaque) << 8 | (int) (b / opaque);
    }
}
