# Using Filmdial

- [Connecting the camera](#connecting-the-camera)
- [Photos](#photos)
- [Trying recipes](#trying-recipes)
- [Your recipes](#your-recipes)
- [Converting and exporting](#converting-and-exporting)
- [Settings](#settings)
- [Shortcuts](#shortcuts)
- [From a shell](#from-a-shell)
- [When something doesn't work](#when-something-doesnt-work)

## Connecting the camera

The X-S10 talks to a computer in one of two ways. Choose it on the camera under
SET UP > CONNECTION SETTING > PC CONNECTION MODE:

| Mode | For |
|---|---|
| USB CARD READER | bringing in photos |
| USB RAW CONV./BACKUP RESTORE | recipes, previews and converting |

Then connect it with a USB cable that carries data, and turn it on. The top of
the window says what Filmdial sees. Only one program at a time can use the
camera.

The camera does the converting itself, with its own processor, so what you see
is what it would have made. It has to stay connected for that, and only converts
RAFs from the same model.

## Photos

### Bringing photos in

![The Photos page](screenshots/photos.jpg)

With the camera on USB CARD READER, plug it in. New photos are copied to
`~/Pictures/filmdial/<yyyy-MM-dd>/` by themselves, each checked against the
bytes the camera sent. Nothing on the card is changed or deleted.

Shooting only RAW is fine: Filmdial shows the preview inside each RAF. The first
time a folder is opened takes a moment; after that it's quick.

### Folders you already have

Photos opens on your imported photos and the folders you added; click into them
and their subfolders, and use the trail at the top or Backspace to go back. Only
RAFs are shown, since recipes can't be used on JPEGs; a RAF says how many
conversions it has, and opening it shows them. Add folder brings in one you
already have without copying or moving anything, and Remove from library takes
it out, leaving its files alone.

You can close the window during an import or an export: Filmdial finishes the job
and then quits. Open it again to get the window back and see how far it is.

### Which recipe was it?

Under each photo is the recipe it was shot with, or else its film simulation.
For that Filmdial reads C1 to C4 when the camera is connected on USB RAW
CONV./BACKUP RESTORE, and remembers them.

### Finding photos

The list at the top of Photos shows every photo a recipe was used on, or the
ones you starred, from all the folders opened so far. Show photos, on a recipe,
goes straight there.

### Stars and trash

F stars the open or selected photos. Delete moves them to the desktop's trash,
after asking, with the JPEGs made from them; in the viewer, a conversion goes
alone. Nothing is deleted for good.

## Trying recipes

### One photo, any recipe

![Trying a recipe on a photo](screenshots/recipes.jpg)

Press Try recipes (T) on an open or selected photo to see it with each recipe,
without saving anything. The strip under the preview holds every RAF of the
folder you have open; ← and → step through it.

Change a setting and the picture follows a moment later. Nothing is saved to the
camera by that. Hold the mouse on the picture to see it as shot. With Live off,
press Render (Ctrl+R) when you want to see it. Save photo (Ctrl+Shift+S) keeps
the picture as a full-size JPEG.

### Four side by side

![One photo in four recipes](screenshots/four.jpg)

Press Four recipes (4) on an open or selected photo: the camera renders it in
four recipes, one after another. Click the one you like and press Save chosen,
change one of them, or press Shuffle for four others.

### Tips

Off until you switch it on in Settings. Suggest, on the same page, has a model
on your own computer look at the photo, pick four recipes and say why. It works
with llama.cpp, Ollama, LM Studio or anything else with an OpenAI-style API and
a model that can see pictures. Only an address on this computer is accepted, so
the photo isn't sent anywhere else.

## Your recipes

### Keeping them

The Recipes page keeps as many as you like on your computer. It starts with a small collection, which you can change or delete. Press Add recipe to
paste one in, or Save to Recipes on the Camera page to keep what's in a slot.
Edit and preview them there, convert photos with them, and press Send to camera
to put one in C1 to C4; what the slot had can be kept in Recipes first. The star
on a recipe makes it a favorite, listed above the others. Under its name is who
made it, with a link to where it's from. For one you found yourself, press Add
who made it.

### Adding one you found

Copy a recipe from a web page, or a picture of one (a screenshot, or a copied
image file), and press Add recipe on the Recipes page, or Ctrl+V. On the Camera
page it goes into a slot. Filmdial shows what it understood and what it couldn't
use, then saves it, or puts it in a slot as unsaved changes. Pictures are read
on your own computer. Settings it isn't sure of are pointed out, so check those.

### Sharing one

![A recipe as a picture](screenshots/card.jpg)

Share recipe, on the Recipes page, makes a picture of it: a photo, who made the
recipe, and its settings, ready to post or send. Anyone with Filmdial can paste
that picture to use the recipe.

### The camera's own slots

The Camera page shows C1–C4 as the camera has them and lets you change their
names and film settings. Before saving, Filmdial makes a backup of the camera's
settings, and it stops if the slot was changed on the camera in the meantime.
Then it writes only what changed and reads it back to be sure. Image size,
quality and the slot's other settings are left alone.

## Converting and exporting

### One photo

![Comparing a conversion with the photo as shot](screenshots/compare.jpg)

Click a photo to open it. Pick a recipe and press Convert on camera. The JPEG is
full size and is saved as `DSCF0001_My_recipe.jpg`, beside the RAF or in a
folder you choose, one per recipe if you like. The viewer shows every version
with its recipe's settings beside it, and Compare puts one beside the photo as
shot.

### Cropping and straightening

Open a photo, pick the version you want and press Crop (R). Drag the corners or
the whole frame, pick a shape, or type your own such as 1080 × 1350, and
straighten with the slider or the arrow keys. Save copy writes the result beside that version as
`DSCF0001_My_recipe_crop.jpg`, with the date, the camera's details and the recipe
kept. The photo itself stays as it is, and the camera isn't needed.

The frame is remembered for each photo, so its next version starts with the same
one. Cropping a photo as shot uses the camera's own JPEG if it's beside the RAF,
else the smaller preview inside the RAF.

### Many photos

Select photos and press Convert (Ctrl+Enter), then pick a recipe: the camera
makes them one after another. Stop ends it after the photo being converted; a
RAF the camera refuses is reported and the rest carry on.

### Exporting

Select photos (Ctrl+click, Shift+click for a run, Ctrl+A for all), press Export,
and pick a folder. Original RAW copies the camera's RAF as is; JPEG XL makes
smaller files of the camera's JPEG and every conversion, about a third of the
size, with the date, the camera's details and the recipe kept. Nothing at the
destination is overwritten.

## Settings

Ctrl+, opens them: where photos are saved, imported and exported, the size and
quality of JPEG XL files, the window's colors and the page it opens on, and
recipe tips. Filmdial follows the Omarchy theme if you pick Desktop, and is in
English and Danish.

## Shortcuts

| Key | Action |
|---|---|
| 1 / 2 / 3 | Camera, photos or recipes |
| Ctrl+Click / Shift+Click | Select a photo / a run of photos |
| Ctrl+A | Select every photo |
| Ctrl+E | Export the selected photos |
| Ctrl+O | Add a folder |
| ← / → | Previous or next version of a photo |
| T | Try recipes on the open or selected photo |
| 4 | See the photo in four recipes side by side |
| ← / → / ↑ / ↓, S (Four recipes) | Choose one, or shuffle |
| F (Photos) | Star the open or selected photos, or remove their stars |
| Delete (Photos) | Move the open or selected photos to the trash |
| ← / → (Camera, Recipes) | Previous or next photo to try recipes on |
| C | Compare with the photo as shot: drag the line between them |
| R | Crop and straighten a copy: ← → straighten by 0.1°, X turns the frame, 0 starts afresh, Enter saves, Esc goes back |
| Z / double-click | Fit or 100% (the wheel zooms where it points, dragging pans) |
| + / − / 0 | Zoom in, out, or fit |
| Ctrl+Enter | Convert the photo, or the selected ones, on the camera |
| Esc | Back to the library |
| Space | Import new photos from the card |
| Backspace / Alt+Up | Up to the folder around this one |
| PgUp / PgDn | Scroll the library |
| Home / End | Newest or oldest photos |
| Ctrl+PgUp / Ctrl+PgDn | Previous or next slot or recipe |
| F (Recipes) | Add the recipe to your favorites, or remove it |
| Ctrl+F | Search the recipes |
| Ctrl+S | Save the slot to the camera, or the recipe |
| Ctrl+D | Save the slot's recipe to Recipes |
| Ctrl+Enter (Recipes) | Send the recipe to a slot on the camera |
| Ctrl+Shift+C (Recipes) | Make a picture of the recipe to share |
| Delete (Recipes) | Delete the recipe |
| Ctrl+V | Paste a recipe, as text or a picture |
| Ctrl+R | Render the recipe preview now |
| Ctrl+Shift+S | Save the preview as a photo |
| Ctrl+Z | Revert the changes |
| Ctrl+, | Settings: where photos are saved, imported and exported, and how the window opens |
| ? | Show or hide the shortcuts |
| Q | Quit (asks first if recipe changes aren't saved) |

## From a shell

    filmdial convert DSCF0001.RAF --recipe "My recipe"     # or --slot C1
    filmdial export DSCF0001.jpg --to ~/Export --jxl       # or --raw

Both take several photos, and `--json` for scripts. They exit with 1 when
something went wrong. `FILMDIAL_LIBRARY=/some/folder filmdial` uses another
library folder for once.

## When something doesn't work

- **"Another program is using the camera".** A file manager or a photo program
  often grabs a camera as soon as it's connected. Close it, or eject the camera
  there, and connect it again.
- **The camera isn't seen at all.** Check PC CONNECTION MODE, then the cable:
  many only charge. Your user also needs permission to use it, which the udev
  rules of `libgphoto2` give.
- **The picture has another dynamic range than the recipe.** DR200 and DR400
  only work on photos taken with at least that range. Others keep what they
  have.
- **Photos have no recipe under them.** Install `exiftool`.

## What Filmdial keeps, and where

| Place | What |
|---|---|
| `~/Pictures/filmdial/` | the photos you bring in, unless you choose another folder |
| `~/.local/share/filmdial/` | recipes, stars, the list of folders, and backups of the camera's settings |
| `~/.cache/filmdial/` | previews; safe to delete, they're made again |

Nothing is sent anywhere. Backups of the camera's settings hold its serial
number, so don't post those.
